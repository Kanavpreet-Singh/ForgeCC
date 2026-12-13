#include "forge/backend/codegen.hpp"

#include "forge/backend/isel.hpp"

namespace forge::x86 {

CodegenResult generate(const ir::Module& module, Allocator allocator) {
    MModule machine = select_instructions(module);
    CodegenResult result;
    AllocationStats& total = result.stats.allocation;
    for (MFunction& fn : machine.functions) {
        const AllocationStats stats = allocate_registers(fn, allocator);
        total.virtual_registers += stats.virtual_registers;
        total.spilled += stats.spilled;
        total.reloads += stats.reloads;
        total.spill_stores += stats.spill_stores;
    }
    result.assembly = emit_assembly(machine, result.stats.instructions);
    return result;
}

}  // namespace forge::x86
