// SPDX-License-Identifier: MPL-2.0
// Copyright © 2021 Skyline Team and Contributors (https://github.com/skyline-emu/)

#pragma once

#include <vk_mem_alloc.h>
#include <common/diagnostic_metrics.h>
#include "fence_cycle.h"

namespace skyline::gpu::memory {
    /**
     * @brief A view into a CPU mapping of a Vulkan buffer
     * @note The mapping **should not** be used after the lifetime of the object has ended
     */
    struct Buffer : public span<u8> {
        VmaAllocator vmaAllocator;
        VmaAllocation vmaAllocation;
        vk::Buffer vkBuffer;
        vk::DeviceSize allocationSize{};

        Buffer(u8 *pointer, size_t size, VmaAllocator vmaAllocator, vk::Buffer vkBuffer, VmaAllocation vmaAllocation, vk::DeviceSize allocationSize = 0)
            : vmaAllocator(vmaAllocator),
              vkBuffer(vkBuffer),
              vmaAllocation(vmaAllocation),
              allocationSize(allocationSize),
              span(pointer, size) {
            if (this->allocationSize)
                ::skyline::diagnostics::GpuMemoryAllocated(this->allocationSize);
        }

        Buffer(const Buffer &) = delete;

        constexpr Buffer(Buffer &&other)
            : vmaAllocator(std::exchange(other.vmaAllocator, nullptr)),
              vmaAllocation(std::exchange(other.vmaAllocation, nullptr)),
              vkBuffer(std::exchange(other.vkBuffer, {})),
              allocationSize(std::exchange(other.allocationSize, 0)),
              span(other) {}

        Buffer &operator=(const Buffer &) = delete;

        Buffer &operator=(Buffer &&other) noexcept;

        ~Buffer();
    };

    /**
     * @brief A Buffer that can be independently attached to a fence cycle
     */
    class StagingBuffer : public Buffer {
        using Buffer::Buffer;
    };

    /**
     * @brief A buffer that directly owns it's own memory
     */
    struct ImportedBuffer : public span<u8> {
        vk::raii::Buffer vkBuffer;
        vk::raii::DeviceMemory vkMemory;
        vk::DeviceSize allocationSize{};

        ImportedBuffer(span<u8> data, vk::raii::Buffer vkBuffer, vk::raii::DeviceMemory vkMemory, vk::DeviceSize allocationSize = 0)
            : vkBuffer{std::move(vkBuffer)},
              vkMemory{std::move(vkMemory)},
              allocationSize{allocationSize},
              span{data} {
            if (this->allocationSize)
                ::skyline::diagnostics::GpuMemoryAllocated(this->allocationSize);
        }

        ImportedBuffer(const ImportedBuffer &) = delete;

        ImportedBuffer(ImportedBuffer &&other)
            : vkBuffer{std::move(other.vkBuffer)},
              vkMemory{std::move(other.vkMemory)},
              allocationSize{std::exchange(other.allocationSize, 0)},
              span{other} {}

        ImportedBuffer &operator=(const ImportedBuffer &) = delete;

        ImportedBuffer &operator=(ImportedBuffer &&other) noexcept {
            if (this != &other) {
                if (allocationSize)
                    ::skyline::diagnostics::GpuMemoryFreed(allocationSize);
                vkBuffer = std::move(other.vkBuffer);
                vkMemory = std::move(other.vkMemory);
                static_cast<span<u8> &>(*this) = other;
                allocationSize = std::exchange(other.allocationSize, 0);
            }
            return *this;
        }

        ~ImportedBuffer() {
            if (allocationSize)
                ::skyline::diagnostics::GpuMemoryFreed(allocationSize);
        }
    };

    /**
     * @brief A Vulkan image which VMA allocates and manages the backing memory for
     * @note Any images created with VMA_ALLOCATION_CREATE_MAPPED_BIT must not be utilized with this since it'll unconditionally unmap when a pointer is present which is illegal when an image was created with that flag as unmapping will be automatically performed on image deletion
     */
    struct Image {
      private:
        u8 *pointer{};

      public:
        VmaAllocator vmaAllocator;
        VmaAllocation vmaAllocation;
        vk::Image vkImage;
        vk::DeviceSize allocationSize{};

        Image(VmaAllocator vmaAllocator, vk::Image vkImage, VmaAllocation vmaAllocation, vk::DeviceSize allocationSize = 0)
            : vmaAllocator(vmaAllocator),
              vkImage(vkImage),
              vmaAllocation(vmaAllocation),
              allocationSize(allocationSize) {
            if (this->allocationSize)
                ::skyline::diagnostics::GpuMemoryAllocated(this->allocationSize);
        }

        Image(u8 *pointer, VmaAllocator vmaAllocator, vk::Image vkImage, VmaAllocation vmaAllocation, vk::DeviceSize allocationSize = 0)
            : pointer(pointer),
              vmaAllocator(vmaAllocator),
              vkImage(vkImage),
              vmaAllocation(vmaAllocation),
              allocationSize(allocationSize) {
            if (this->allocationSize)
                ::skyline::diagnostics::GpuMemoryAllocated(this->allocationSize);
        }

        Image(const Image &) = delete;

        constexpr Image(Image &&other)
            : pointer(std::exchange(other.pointer, nullptr)),
              vmaAllocator(std::exchange(other.vmaAllocator, nullptr)),
              vmaAllocation(std::exchange(other.vmaAllocation, nullptr)),
              vkImage(std::exchange(other.vkImage, {})),
              allocationSize(std::exchange(other.allocationSize, 0)) {}

        Image &operator=(const Image &) = delete;

        Image &operator=(Image &&other) noexcept;

        ~Image();

        /**
         * @return A pointer to a mapping of the image on the CPU
         * @note If the image isn't already mapped on the CPU, this creates a mapping for it
         */
        u8 *data();
    };

    /**
     * @brief An abstraction over memory operations done in Vulkan, it's used for all allocations on the host GPU
     */
    class MemoryManager {
      private:
        GPU &gpu;
        VmaAllocator vmaAllocator{VK_NULL_HANDLE};

      public:
        MemoryManager(GPU &gpu);

        ~MemoryManager();

        /**
         * @brief Creates a buffer which is optimized for staging (Transfer Source)
         */
        std::shared_ptr<StagingBuffer> AllocateStagingBuffer(vk::DeviceSize size);

        /**
         * @brief Creates a buffer with a CPU mapping and all usage flags
         */
        Buffer AllocateBuffer(vk::DeviceSize size);

        /**
         * @brief Creates an image which is allocated and deallocated using RAII
         */
        Image AllocateImage(const vk::ImageCreateInfo &createInfo);

        /**
         * @brief Creates an image which is allocated and deallocated using RAII and is optimal for being mapped on the CPU
         */
        Image AllocateMappedImage(const vk::ImageCreateInfo &createInfo);

        /**
         * @brief Maps the input CPU mapped region into a new buffer
         */
        ImportedBuffer ImportBuffer(span<u8> cpuMapping);
    };
}
