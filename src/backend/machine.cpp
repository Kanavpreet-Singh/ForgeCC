#include "forge/backend/machine.hpp"

namespace forge::x86 {

const char* reg_name(MReg r) {
    static constexpr const char* names[] = {
        "%rax",   "%rcx",   "%rdx",   "%rbx",   "%rsp",   "%rbp",   "%rsi",   "%rdi",
        "%r8",    "%r9",    "%r10",   "%r11",   "%r12",   "%r13",   "%r14",   "%r15",
        "%xmm0",  "%xmm1",  "%xmm2",  "%xmm3",  "%xmm4",  "%xmm5",  "%xmm6",  "%xmm7",
        "%xmm8",  "%xmm9",  "%xmm10", "%xmm11", "%xmm12", "%xmm13", "%xmm14", "%xmm15"};
    return r < kPhysRegs ? names[r] : "%?";
}

}  // namespace forge::x86
