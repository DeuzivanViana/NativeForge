// Chooses the kernels of ggml that fit this phone. Its two copies are in libwhisper.a under names of their own; see
// build_whisper in ../build-android-libs.sh.
#include <asm/hwcap.h>
#include <sys/auxv.h>

struct ggml_backend_reg;
struct ggml_backend_reg *nf_base_ggml_backend_cpu_reg(void);
struct ggml_backend_reg *nf_fast_ggml_backend_cpu_reg(void);

struct ggml_backend_reg *ggml_backend_cpu_reg(void);
struct ggml_backend_reg *ggml_backend_cpu_reg(void) {
    const unsigned long needed = HWCAP_ASIMDDP | HWCAP_ASIMDHP | HWCAP_FPHP | HWCAP_ATOMICS | HWCAP_ASIMDRDM;
    return (getauxval(AT_HWCAP) & needed) == needed ? nf_fast_ggml_backend_cpu_reg() : nf_base_ggml_backend_cpu_reg();
}
