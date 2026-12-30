// Nova MovixStudio: este ggml carga sus backends (CPU, Vulkan) en tiempo de ejecución y no exporta sus
// funciones para enlazarlas. Se incluye delante de cada archivo y las sustituye por el registro.
// Quien use la biblioteca debe haber llamado antes a ggml_backend_load_all().
#pragma once
#ifdef __cplusplus
#include "ggml-backend.h"
#include "ggml-cpu.h"
#include "ggml-vulkan.h"
#include <cstdio>

inline ggml_backend_t nova_cpu_init()
{
    return ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_CPU, nullptr);
}
inline bool nova_is_cpu(ggml_backend_t backend)
{
    ggml_backend_dev_t dev = backend ? ggml_backend_get_device(backend) : nullptr;
    return dev && ggml_backend_dev_type(dev) == GGML_BACKEND_DEVICE_TYPE_CPU;
}
inline void nova_cpu_set_n_threads(ggml_backend_t backend, int threads)
{
    ggml_backend_dev_t dev = ggml_backend_get_device(backend);
    auto set = (ggml_backend_set_n_threads_t) ggml_backend_reg_get_proc_address(ggml_backend_dev_backend_reg(dev), "ggml_backend_set_n_threads");
    if (set)
        set(backend, threads);
}
inline ggml_backend_t nova_vk_init(size_t)
{
    return ggml_backend_init_by_type(GGML_BACKEND_DEVICE_TYPE_GPU, nullptr);
}
inline void nova_vk_description(int, char * text, size_t size)
{
    ggml_backend_dev_t dev = ggml_backend_dev_by_type(GGML_BACKEND_DEVICE_TYPE_GPU);
    std::snprintf(text, size, "%s", dev ? ggml_backend_dev_description(dev) : "");
}
#define ggml_backend_cpu_init nova_cpu_init
#define ggml_backend_is_cpu nova_is_cpu
#define ggml_backend_cpu_set_n_threads nova_cpu_set_n_threads
#define ggml_backend_vk_init nova_vk_init
#define ggml_backend_vk_get_device_description nova_vk_description
#endif
