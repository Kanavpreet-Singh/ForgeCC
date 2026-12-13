#pragma once

#include <functional>
#include <string>
#include <vector>

#include "forge/ir/ir.hpp"

namespace forge::opt {

struct Pass {
    std::string name;
    std::function<bool(ir::Function&)> run;
};

enum class Level { O0, O1, O2 };

/// Runs registered passes over a module.
class PassManager {
public:
    /// Called after every pass that changed a function.
    using Observer = std::function<void(const std::string& pass, const ir::Function& fn)>;

    /// The standard pipeline for an optimization level.
    [[nodiscard]] static PassManager for_level(Level level);

    /// Appends a pass that runs once, in registration order.
    void add(Pass pass) { setup_.push_back(std::move(pass)); }
    /// Appends a pass to the group repeated until nothing changes.
    void add_iterated(Pass pass) { iterated_.push_back(std::move(pass)); }

    void set_observer(Observer observer) { observer_ = std::move(observer); }

    void run(ir::Module& module) const;

private:
    bool apply(const Pass& pass, ir::Function& fn) const;

    std::vector<Pass> setup_;
    std::vector<Pass> iterated_;
    Observer observer_;
};

}  // namespace forge::opt
