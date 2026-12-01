#include "core/Faces.h"

#include <algorithm>

namespace movix::core {

bool FaceBlur::covers(TimeUs from, TimeUs to) const
{
    // Una décima de margen: el último fotograma de un tramo empieza un poco antes de su final.
    constexpr TimeUs kTolerance = 100'000;
    return data && data->from <= from + kTolerance && data->to >= to - kTolerance;
}

std::vector<FaceRegion> facesAt(const FaceBlur& blur, TimeUs time)
{
    std::vector<FaceRegion> out;
    if (!blur.enabled || !blur.data)
        return out;
    const float grow = float(1.0 + std::clamp(blur.margin, 0.0, 2.0));
    for (size_t i = 0; i < blur.data->tracks.size(); ++i) {
        const auto& keys = blur.data->tracks[i].keys;
        if (keys.empty() || time < keys.front().time - kFaceSlack || time > keys.back().time + kFaceSlack
            || std::find(blur.excluded.begin(), blur.excluded.end(), int(i)) != blur.excluded.end())
            continue;
        const auto next = std::lower_bound(keys.begin(), keys.end(), time,
                                           [](const FaceKey& k, TimeUs t) { return k.time < t; });
        FaceKey k = next == keys.end() ? keys.back() : *next;
        if (next != keys.begin() && next != keys.end() && next->time != time) { // entre dos claves
            const FaceKey& a = *(next - 1);
            const float f = float(double(time - a.time) / double(std::max<TimeUs>(1, next->time - a.time)));
            k = {time, a.x + (next->x - a.x) * f, a.y + (next->y - a.y) * f, a.width + (next->width - a.width) * f,
                 a.height + (next->height - a.height) * f};
        }
        out.push_back({k.x, k.y, k.width * grow, k.height * grow});
    }
    return out;
}

} // namespace movix::core
