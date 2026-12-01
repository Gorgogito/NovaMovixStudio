// Pantalla, región o ventana con Windows.Graphics.Capture. Los fotogramas se piden cuando se
// necesitan (sin esperar): con la imagen quieta, sigue valiendo el último.
#include "record/VideoSource.h"

extern "C" {
#include <libavutil/frame.h>
}

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32

#include <windows.h>

#include <combaseapi.h>

#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi.h>

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>

namespace movix::record {

namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
namespace wdx = winrt::Windows::Graphics::DirectX;
using winrt::com_ptr;

std::string toUtf8(const wchar_t* text)
{
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1)
        return {};
    std::string out(size_t(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::vector<HMONITOR> monitorHandles()
{
    std::vector<HMONITOR> list;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR m, HDC, LPRECT, LPARAM data) -> BOOL {
            reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(m);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&list));
    return list;
}

class ScreenSource : public VideoSource {
public:
    ~ScreenSource() override
    {
        try {
            if (m_session)
                m_session.Close();
            if (m_pool)
                m_pool.Close();
        } catch (const winrt::hresult_error&) {
        }
    }

    void open(const ScreenOptions& options) // lanza winrt::hresult_error
    {
        m_options = options;
        if (!wgc::GraphicsCaptureSession::IsSupported())
            throw winrt::hresult_error(E_NOTIMPL, L"Windows no permite capturar la pantalla.");
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                               m_device.put(), nullptr, m_context.put()));
        const com_ptr<IDXGIDevice> dxgi = m_device.as<IDXGIDevice>();
        com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
        m_runtimeDevice = inspectable.as<wdx::Direct3D11::IDirect3DDevice>();

        const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        const winrt::guid itemId = winrt::guid_of<ABI::Windows::Graphics::Capture::IGraphicsCaptureItem>();
        if (options.window) {
            m_window = reinterpret_cast<HWND>(options.window);
            if (!IsWindow(m_window))
                throw winrt::hresult_error(E_INVALIDARG, L"La ventana ya no existe.");
            winrt::check_hresult(interop->CreateForWindow(m_window, itemId, winrt::put_abi(m_item)));
        } else {
            const auto handles = monitorHandles();
            if (options.monitor < 0 || options.monitor >= int(handles.size()))
                throw winrt::hresult_error(E_INVALIDARG, L"La pantalla elegida ya no está disponible.");
            winrt::check_hresult(interop->CreateForMonitor(handles[size_t(options.monitor)], itemId, winrt::put_abi(m_item)));
        }
        m_size = m_item.Size();
        m_pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(m_runtimeDevice, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                                                                     2, m_size);
        m_session = m_pool.CreateCaptureSession(m_item);
        try {
            m_session.IsCursorCaptureEnabled(options.cursor);
        } catch (const winrt::hresult_error&) { // Windows anterior a 2004: el cursor se ve
        }
        try {
            m_session.IsBorderRequired(false); // sin el borde amarillo (Windows 11)
        } catch (const winrt::hresult_error&) {
        }
        m_session.StartCapture();
    }

    std::shared_ptr<AVFrame> latest() override
    {
        try {
            wgc::Direct3D11CaptureFrame frame{nullptr};
            while (auto next = m_pool.TryGetNextFrame()) // solo interesa el más reciente
                frame = next;
            if (frame)
                read(frame);
            if (m_window && !IsWindow(m_window))
                m_error = "La ventana que se grababa se cerró.";
        } catch (const winrt::hresult_error& e) {
            m_error = "La captura de pantalla falló: " + winrt::to_string(e.message());
        }
        return m_latest;
    }

    std::string error() const override { return m_error; }

private:
    void read(const wgc::Direct3D11CaptureFrame& frame)
    {
        const auto content = frame.ContentSize();
        const auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        const int width = std::min<int>(content.Width, int(desc.Width)), height = std::min<int>(content.Height, int(desc.Height));
        if (width > 1 && height > 1)
            copy(texture.get(), width, height);
        if (content.Width != m_size.Width || content.Height != m_size.Height) { // la ventana cambió de tamaño
            m_size = content;
            if (content.Width > 0 && content.Height > 0)
                m_pool.Recreate(m_runtimeDevice, wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, m_size);
        }
    }

    // La región pedida del fotograma, a memoria.
    void copy(ID3D11Texture2D* texture, int width, int height)
    {
        const int x = std::clamp(int(std::lround(m_options.x * width)), 0, width - 2);
        const int y = std::clamp(int(std::lround(m_options.y * height)), 0, height - 2);
        const int w = std::clamp(int(std::lround(m_options.width * width)), 2, width - x);
        const int h = std::clamp(int(std::lround(m_options.height * height)), 2, height - y);
        D3D11_TEXTURE2D_DESC desc{};
        if (m_staging)
            m_staging->GetDesc(&desc);
        if (!m_staging || int(desc.Width) != w || int(desc.Height) != h) {
            desc = {};
            desc.Width = UINT(w);
            desc.Height = UINT(h);
            desc.MipLevels = desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            m_staging = nullptr;
            winrt::check_hresult(m_device->CreateTexture2D(&desc, nullptr, m_staging.put()));
        }
        const D3D11_BOX box{UINT(x), UINT(y), 0, UINT(x + w), UINT(y + h), 1};
        m_context->CopySubresourceRegion(m_staging.get(), 0, 0, 0, 0, texture, 0, &box);
        std::shared_ptr<AVFrame> image(av_frame_alloc(), [](AVFrame* f) { av_frame_free(&f); });
        image->format = AV_PIX_FMT_BGRA;
        image->width = w;
        image->height = h;
        if (av_frame_get_buffer(image.get(), 0) < 0)
            return;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        winrt::check_hresult(m_context->Map(m_staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        for (int row = 0; row < h; ++row)
            std::memcpy(image->data[0] + ptrdiff_t(row) * image->linesize[0],
                        static_cast<const uint8_t*>(mapped.pData) + size_t(row) * mapped.RowPitch, size_t(w) * 4);
        m_context->Unmap(m_staging.get(), 0);
        m_latest = std::move(image);
    }

    ScreenOptions m_options;
    HWND m_window = nullptr;
    com_ptr<ID3D11Device> m_device;
    com_ptr<ID3D11DeviceContext> m_context;
    com_ptr<ID3D11Texture2D> m_staging;
    wdx::Direct3D11::IDirect3DDevice m_runtimeDevice{nullptr};
    wgc::GraphicsCaptureItem m_item{nullptr};
    wgc::Direct3D11CaptureFramePool m_pool{nullptr};
    wgc::GraphicsCaptureSession m_session{nullptr};
    winrt::Windows::Graphics::SizeInt32 m_size{};
    std::shared_ptr<AVFrame> m_latest;
    std::string m_error;
};

} // namespace

std::unique_ptr<VideoSource> openScreen(const ScreenOptions& options, std::string* error)
{
    // El apartamento multihilo se mantiene mientras viva el proceso: C++/WinRT guarda objetos de
    // Windows entre llamadas y, si el apartamento se cerrara al acabar el hilo que graba, la
    // siguiente grabación fallaría al usarlos.
    static const HRESULT apartment = [] {
        static CO_MTA_USAGE_COOKIE cookie;
        return CoIncrementMTAUsage(&cookie);
    }();
    (void)apartment;
    try {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } catch (const winrt::hresult_error&) { // el hilo ya tenía otro: sirve igual
    }
    try {
        auto source = std::make_unique<ScreenSource>();
        source->open(options);
        return source;
    } catch (const winrt::hresult_error& e) {
        if (error)
            *error = "No se pudo capturar la pantalla: " + winrt::to_string(e.message());
        return nullptr;
    }
}

std::vector<Monitor> monitors()
{
    std::vector<Monitor> list;
    for (HMONITOR handle : monitorHandles()) {
        MONITORINFOEXW info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(handle, &info))
            continue;
        const RECT& r = info.rcMonitor;
        const bool primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
        list.push_back({"Pantalla " + std::to_string(list.size() + 1), int(r.left), int(r.top), int(r.right - r.left),
                        int(r.bottom - r.top), primary});
    }
    return list;
}

std::vector<Window> windows()
{
    std::vector<Window> list;
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (process == GetCurrentProcessId() || !IsWindowVisible(window) || IsIconic(window)
                || (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
                return TRUE;
            BOOL cloaked = FALSE; // en otro escritorio virtual o suspendida
            if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked)
                return TRUE;
            wchar_t title[256];
            if (GetWindowTextW(window, title, 256) > 0)
                reinterpret_cast<std::vector<Window>*>(data)->push_back({reinterpret_cast<std::uintptr_t>(window), toUtf8(title)});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&list));
    return list;
}

} // namespace movix::record

#else

namespace movix::record {

std::unique_ptr<VideoSource> openScreen(const ScreenOptions&, std::string* error)
{
    if (error)
        *error = "La captura de pantalla solo está disponible en Windows.";
    return nullptr;
}
std::vector<Monitor> monitors()
{
    return {};
}
std::vector<Window> windows()
{
    return {};
}

} // namespace movix::record

#endif
