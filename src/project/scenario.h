#pragma once

#include "presets.h"

#include <string>
#include <vector>

namespace psl
{
    class ScenarioLibrary
    {
    public:
        bool load(const std::vector<std::string>& paths, std::string& error);
        void clear();

        const std::vector<Preset>& all() const;
        const Preset* find(const std::string& id) const;
        const Preset* find_for_pixel(const std::string& pixel) const;
        std::vector<std::string> ids() const;
        bool empty() const;

    private:
        std::vector<Preset> presets_;
    };

    bool load_scenario_file(const std::string& path, Preset& preset, std::string& error);
    bool save_scenario_file(const std::string& path, const Preset& preset, std::string& error);
} // namespace psl
