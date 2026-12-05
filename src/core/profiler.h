#pragma once

#include <array>
#include <cstdint>

namespace psl
{
    enum FrameSampleFlag : std::uint16_t
    {
        FrameSampleFlagNone = 0,
        FrameSampleFlagDeviceReset = 1u << 0,
        FrameSampleFlagFrameRateChange = 1u << 1,
    };

    struct FrameSample
    {
        std::uint64_t frame_index = 0;
        float wall_ms = 0.0f;
        float tick_ms = 0.0f;
        float workflow_ms = 0.0f;
        float prepare_ms = 0.0f;
        float scene_ms = 0.0f;
        float ui_ms = 0.0f;
        float present_ms = 0.0f;
        float idle_ms = 0.0f;
        float gpu_draw_ms = 0.0f;
        float gpu_scene_ms = 0.0f;
        float gpu_frame_ms = 0.0f;
        bool gpu_valid = false;
        bool gpu_draw_valid = false;
        std::uint32_t draw_calls = 0;
        std::uint32_t triangles = 0;
        std::uint32_t texture_binds = 0;
        std::uint32_t constant_bytes = 0;
        std::uint32_t mesh_uploads = 0;
        std::uint32_t state_changes = 0;
        std::uint32_t shader_switches = 0;
        std::uint16_t flags = 0;
    };

    class Profiler
    {
    public:
        static constexpr int kCapacity = 240;

        void begin_frame(double wall_ms);
        FrameSample& frame();
        void end_frame(std::uint16_t flags);

        void pause();
        void resume();
        bool paused() const;
        void reset();

        bool has_samples() const;
        int sample_count() const;
        int clean_sample_count() const;
        int gpu_sample_count() const;
        std::uint64_t frames_recorded() const;

        const FrameSample& last() const;
        const FrameSample& average() const;
        const FrameSample& maximum() const;

        const std::array<FrameSample, kCapacity>& samples() const;
        int newest_index() const;

        const std::array<float, kCapacity>& wall_history() const;
        int wall_history_size() const;
        int wall_history_offset() const;

        const std::array<float, kCapacity>& gpu_history() const;
        int gpu_history_size() const;
        int gpu_history_offset() const;

    private:
        struct Totals
        {
            double wall_ms = 0.0;
            double tick_ms = 0.0;
            double workflow_ms = 0.0;
            double prepare_ms = 0.0;
            double scene_ms = 0.0;
            double ui_ms = 0.0;
            double present_ms = 0.0;
            double idle_ms = 0.0;
            double gpu_draw_ms = 0.0;
            double gpu_scene_ms = 0.0;
            double gpu_frame_ms = 0.0;
            std::uint64_t gpu_samples = 0;
            std::uint64_t gpu_draw_samples = 0;
            std::uint64_t draw_calls = 0;
            std::uint64_t triangles = 0;
            std::uint64_t texture_binds = 0;
            std::uint64_t constant_bytes = 0;
            std::uint64_t mesh_uploads = 0;
            std::uint64_t state_changes = 0;
            std::uint64_t shader_switches = 0;
        };

        void update_average();

        std::array<FrameSample, kCapacity> samples_{};
        std::array<float, kCapacity> wall_history_{};
        std::array<float, kCapacity> gpu_history_{};
        FrameSample pending_{};
        FrameSample last_{};
        FrameSample average_{};
        FrameSample maximum_{};
        Totals totals_{};
        std::uint64_t frames_recorded_ = 0;
        int sample_count_ = 0;
        int clean_count_ = 0;
        int head_ = 0;
        int history_head_ = 0;
        int history_count_ = 0;
        int gpu_history_head_ = 0;
        int gpu_history_count_ = 0;
        bool active_ = false;
        bool paused_ = false;
    };
} // namespace psl
