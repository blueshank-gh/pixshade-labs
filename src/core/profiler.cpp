#include "profiler.h"

#include <algorithm>

namespace psl
{
    void Profiler::begin_frame(double wall_ms)
    {
        pending_ = FrameSample{};
        pending_.wall_ms = static_cast<float>(wall_ms);
        active_ = true;
    }

    FrameSample& Profiler::frame()
    {
        return pending_;
    }

    void Profiler::end_frame(std::uint16_t flags)
    {
        if (!active_)
        {
            return;
        }
        active_ = false;
        if (paused_)
        {
            return;
        }

        FrameSample sample = pending_;
        sample.flags = flags;
        sample.idle_ms = std::max(
            0.0f, sample.wall_ms - (sample.tick_ms + sample.workflow_ms + sample.prepare_ms + sample.scene_ms + sample.ui_ms + sample.present_ms));

        samples_[head_] = sample;
        head_ = (head_ + 1) % kCapacity;
        if (sample_count_ < kCapacity)
        {
            ++sample_count_;
        }

        wall_history_[history_head_] = sample.wall_ms;
        history_head_ = (history_head_ + 1) % kCapacity;
        if (history_count_ < kCapacity)
        {
            ++history_count_;
        }

        if (sample.gpu_valid)
        {
            gpu_history_[gpu_history_head_] = sample.gpu_frame_ms;
            gpu_history_head_ = (gpu_history_head_ + 1) % kCapacity;
            if (gpu_history_count_ < kCapacity)
            {
                ++gpu_history_count_;
            }
        }

        last_ = sample;
        ++frames_recorded_;

        if (flags != 0)
        {
            return;
        }

        if (clean_count_ == 0)
        {
            maximum_ = sample;
        }
        else
        {
            maximum_.wall_ms = std::max(maximum_.wall_ms, sample.wall_ms);
            maximum_.tick_ms = std::max(maximum_.tick_ms, sample.tick_ms);
            maximum_.workflow_ms = std::max(maximum_.workflow_ms, sample.workflow_ms);
            maximum_.prepare_ms = std::max(maximum_.prepare_ms, sample.prepare_ms);
            maximum_.scene_ms = std::max(maximum_.scene_ms, sample.scene_ms);
            maximum_.ui_ms = std::max(maximum_.ui_ms, sample.ui_ms);
            maximum_.present_ms = std::max(maximum_.present_ms, sample.present_ms);
            maximum_.idle_ms = std::max(maximum_.idle_ms, sample.idle_ms);
            if (sample.gpu_valid)
            {
                maximum_.gpu_draw_ms = std::max(maximum_.gpu_draw_ms, sample.gpu_draw_ms);
                maximum_.gpu_scene_ms = std::max(maximum_.gpu_scene_ms, sample.gpu_scene_ms);
                maximum_.gpu_frame_ms = std::max(maximum_.gpu_frame_ms, sample.gpu_frame_ms);
                maximum_.gpu_valid = true;
                maximum_.gpu_draw_valid = maximum_.gpu_draw_valid || sample.gpu_draw_valid;
            }
            maximum_.draw_calls = std::max(maximum_.draw_calls, sample.draw_calls);
            maximum_.triangles = std::max(maximum_.triangles, sample.triangles);
            maximum_.texture_binds = std::max(maximum_.texture_binds, sample.texture_binds);
            maximum_.constant_bytes = std::max(maximum_.constant_bytes, sample.constant_bytes);
            maximum_.mesh_uploads = std::max(maximum_.mesh_uploads, sample.mesh_uploads);
            maximum_.state_changes = std::max(maximum_.state_changes, sample.state_changes);
            maximum_.shader_switches = std::max(maximum_.shader_switches, sample.shader_switches);
        }

        totals_.wall_ms += sample.wall_ms;
        totals_.tick_ms += sample.tick_ms;
        totals_.workflow_ms += sample.workflow_ms;
        totals_.prepare_ms += sample.prepare_ms;
        totals_.scene_ms += sample.scene_ms;
        totals_.ui_ms += sample.ui_ms;
        totals_.present_ms += sample.present_ms;
        totals_.idle_ms += sample.idle_ms;
        if (sample.gpu_valid)
        {
            totals_.gpu_scene_ms += sample.gpu_scene_ms;
            totals_.gpu_frame_ms += sample.gpu_frame_ms;
            if (sample.gpu_draw_valid)
            {
                totals_.gpu_draw_ms += sample.gpu_draw_ms;
                ++totals_.gpu_draw_samples;
            }
            ++totals_.gpu_samples;
        }
        totals_.draw_calls += sample.draw_calls;
        totals_.triangles += sample.triangles;
        totals_.texture_binds += sample.texture_binds;
        totals_.constant_bytes += sample.constant_bytes;
        totals_.mesh_uploads += sample.mesh_uploads;
        totals_.state_changes += sample.state_changes;
        totals_.shader_switches += sample.shader_switches;
        ++clean_count_;
        update_average();
    }

    void Profiler::pause()
    {
        paused_ = true;
    }

    void Profiler::resume()
    {
        paused_ = false;
    }

    bool Profiler::paused() const
    {
        return paused_;
    }

    void Profiler::reset()
    {
        samples_.fill(FrameSample{});
        wall_history_.fill(0.0f);
        gpu_history_.fill(0.0f);
        pending_ = FrameSample{};
        last_ = FrameSample{};
        average_ = FrameSample{};
        maximum_ = FrameSample{};
        totals_ = Totals{};
        frames_recorded_ = 0;
        sample_count_ = 0;
        clean_count_ = 0;
        head_ = 0;
        history_head_ = 0;
        history_count_ = 0;
        gpu_history_head_ = 0;
        gpu_history_count_ = 0;
        active_ = false;
    }

    bool Profiler::has_samples() const
    {
        return sample_count_ > 0;
    }

    int Profiler::sample_count() const
    {
        return sample_count_;
    }

    int Profiler::clean_sample_count() const
    {
        return clean_count_;
    }

    int Profiler::gpu_sample_count() const
    {
        return static_cast<int>(totals_.gpu_samples);
    }

    std::uint64_t Profiler::frames_recorded() const
    {
        return frames_recorded_;
    }

    const FrameSample& Profiler::last() const
    {
        return last_;
    }

    const FrameSample& Profiler::average() const
    {
        return average_;
    }

    const FrameSample& Profiler::maximum() const
    {
        return maximum_;
    }

    const std::array<FrameSample, Profiler::kCapacity>& Profiler::samples() const
    {
        return samples_;
    }

    int Profiler::newest_index() const
    {
        if (sample_count_ == 0)
        {
            return -1;
        }
        return (head_ - 1 + kCapacity) % kCapacity;
    }

    const std::array<float, Profiler::kCapacity>& Profiler::wall_history() const
    {
        return wall_history_;
    }

    int Profiler::wall_history_size() const
    {
        return history_count_;
    }

    int Profiler::wall_history_offset() const
    {
        return history_count_ < kCapacity ? 0 : history_head_;
    }

    const std::array<float, Profiler::kCapacity>& Profiler::gpu_history() const
    {
        return gpu_history_;
    }

    int Profiler::gpu_history_size() const
    {
        return gpu_history_count_;
    }

    int Profiler::gpu_history_offset() const
    {
        return gpu_history_count_ < kCapacity ? 0 : gpu_history_head_;
    }

    void Profiler::update_average()
    {
        if (clean_count_ <= 0)
        {
            average_ = FrameSample{};
            return;
        }
        const double count = static_cast<double>(clean_count_);
        const std::uint64_t integer_count = static_cast<std::uint64_t>(clean_count_);
        average_.wall_ms = static_cast<float>(totals_.wall_ms / count);
        average_.tick_ms = static_cast<float>(totals_.tick_ms / count);
        average_.workflow_ms = static_cast<float>(totals_.workflow_ms / count);
        average_.prepare_ms = static_cast<float>(totals_.prepare_ms / count);
        average_.scene_ms = static_cast<float>(totals_.scene_ms / count);
        average_.ui_ms = static_cast<float>(totals_.ui_ms / count);
        average_.present_ms = static_cast<float>(totals_.present_ms / count);
        average_.idle_ms = static_cast<float>(totals_.idle_ms / count);
        if (totals_.gpu_samples > 0)
        {
            const double gpu_count = static_cast<double>(totals_.gpu_samples);
            const double gpu_draw_count = static_cast<double>(totals_.gpu_draw_samples);
            average_.gpu_draw_ms = gpu_draw_count > 0.0 ? static_cast<float>(totals_.gpu_draw_ms / gpu_draw_count) : 0.0f;
            average_.gpu_scene_ms = static_cast<float>(totals_.gpu_scene_ms / gpu_count);
            average_.gpu_frame_ms = static_cast<float>(totals_.gpu_frame_ms / gpu_count);
            average_.gpu_valid = true;
            average_.gpu_draw_valid = totals_.gpu_draw_samples > 0;
        }
        average_.draw_calls = static_cast<std::uint32_t>(totals_.draw_calls / integer_count);
        average_.triangles = static_cast<std::uint32_t>(totals_.triangles / integer_count);
        average_.texture_binds = static_cast<std::uint32_t>(totals_.texture_binds / integer_count);
        average_.constant_bytes = static_cast<std::uint32_t>(totals_.constant_bytes / integer_count);
        average_.mesh_uploads = static_cast<std::uint32_t>(totals_.mesh_uploads / integer_count);
        average_.state_changes = static_cast<std::uint32_t>(totals_.state_changes / integer_count);
        average_.shader_switches = static_cast<std::uint32_t>(totals_.shader_switches / integer_count);
    }
} // namespace psl
