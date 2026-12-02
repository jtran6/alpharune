#include "agents/alpha_model_evaluator.h"

#include "ml/libtorch_evaluator.h"

#include <filesystem>
#include <stdexcept>

namespace riftbound {

std::shared_ptr<::open_spiel::algorithms::Evaluator>
makeAlphaModelEvaluator(const std::string& checkpoint_path) {
    if (checkpoint_path.empty())
        throw std::runtime_error("alpha model=: empty path");
    if (!std::filesystem::exists(checkpoint_path))
        throw std::runtime_error("alpha model='" + checkpoint_path + "': file not found");
    try {
        return ml::makeLibTorchEvaluator(checkpoint_path);
    } catch (const std::exception& e) {
        throw std::runtime_error("alpha model='" + checkpoint_path + "': " + e.what());
    }
}

}  // namespace riftbound
