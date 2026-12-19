// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#pragma once

#include "aql_queue.h"
#include "rocjitsu/code/kernel_descriptor_abi.h"

#include "rocjitsu/base/rj_compiler.h"
RJ_DIAGNOSTIC_PUSH
RJ_DIAGNOSTIC_IGNORE_PEDANTIC
#include "hsa/amd_hsa_queue.h"
RJ_DIAGNOSTIC_POP

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace tensilelite::bench {

class gfx90a_scratch_queue {
    using ring = rocjitsu::test::AqlQueue;
    using descriptor = rocjitsu::amdhsa::kernel_descriptor_t;
    using command_processor = rocjitsu::amdgpu::CommandProcessor;
    using gpu_memory = rocjitsu::amdgpu::GpuMemory;

    static constexpr std::uint64_t queue_address = ring::DEFAULT_READ_PTR_ADDR;
    static constexpr std::uint64_t scratch_address = 0x9'0000'0000;
    static constexpr unsigned wave_slots = 256;
    static constexpr unsigned wave_size = 64;
    static constexpr unsigned max_private_bytes_per_lane = 256;
    static constexpr unsigned bytes_per_wave = wave_size * max_private_bytes_per_lane;
    static constexpr unsigned backing_bytes = wave_slots * bytes_per_wave;
    static constexpr unsigned wave_size_granule = 1024;

public:
    gfx90a_scratch_queue(gpu_memory& memory, command_processor& processor)
        : memory_(memory), processor_(processor) {
        const std::vector<std::uint8_t> backing(backing_bytes);
        memory_.load_image(backing.data(), backing.size(), scratch_address);

        amd_queue_v2_t queue{};
        queue.scratch_backing_memory_location = scratch_address;
        queue.scratch_resource_descriptor[0] = static_cast<std::uint32_t>(scratch_address);
        queue.scratch_resource_descriptor[1] = (scratch_address >> 32) | (1u << 31);
        queue.scratch_resource_descriptor[2] = backing_bytes;
        // Match the gfx90a wave64 private buffer descriptor with lane indexing and swizzle.
        queue.scratch_resource_descriptor[3] = 0x21e14fac;
        queue.compute_tmpring_size = wave_slots | ((bytes_per_wave / wave_size_granule) << 12);
        memory_.load_image(reinterpret_cast<const std::uint8_t*>(&queue), sizeof(queue), queue_address);

        rocjitsu::amdgpu::ComputeQueueConfig config{};
        config.queue_id = 1;
        config.ring_base_va = ring::DEFAULT_RING_ADDR;
        config.ring_size = ring::DEFAULT_RING_SIZE;
        config.read_ptr_va = queue_address + offsetof(amd_queue_t, read_dispatch_id);
        config.write_ptr_va = queue_address + offsetof(amd_queue_t, write_dispatch_id);
        config.doorbell_base = &doorbell_;
        config.doorbell_mode = rocjitsu::amdgpu::QueueDoorbellMode::HostPolled;
        // The command processor initializes the private buffer SGPRs from this queue's metadata.
        config.uses_kfd_queue_abi = true;
        processor_.register_queue(std::move(config));
    }

    gfx90a_scratch_queue(const gfx90a_scratch_queue&) = delete;
    gfx90a_scratch_queue& operator=(const gfx90a_scratch_queue&) = delete;

    void submit(const hsa_kernel_dispatch_packet_t& packet) {
        const auto private_bytes = memory_.read32(
            packet.kernel_object + offsetof(descriptor, private_segment_fixed_size));
        if (private_bytes > max_private_bytes_per_lane || packet.private_segment_size > max_private_bytes_per_lane)
            throw std::invalid_argument("gfx90a scratch replay supports at most 256 private bytes per lane");

        const auto slot = write_index_ % (ring::DEFAULT_RING_SIZE / sizeof(packet));
        memory_.load_image(reinterpret_cast<const std::uint8_t*>(&packet), sizeof(packet),
                           ring::DEFAULT_RING_ADDR + slot * sizeof(packet));
        ++write_index_;
        doorbell_ = write_index_;
        memory_.write64(queue_address + offsetof(amd_queue_t, write_dispatch_id), write_index_);
        processor_.engine()->schedule_event_now(processor_.doorbell_event());
    }

private:
    gpu_memory& memory_;
    command_processor& processor_;
    std::uint64_t write_index_ = 0;
    std::uint64_t doorbell_ = 0;
};

}
