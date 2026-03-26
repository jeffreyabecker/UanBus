#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ch32fun.h"

namespace ch32m007e8u6
{
    class Ws2812SpiDmaInterruptRouter
    {
    public:
        static void bind(void *context, void (*handler)(void *))
        {
            contextRef() = context;
            handlerRef() = handler;
        }

        static void handleInterrupt()
        {
            void (*handler)(void *) = handlerRef();
            if (handler != NULL)
            {
                handler(contextRef());
            }
        }

    private:
        static void *&contextRef()
        {
            static void *context = NULL;
            return context;
        }

        static void (*&handlerRef())(void *)
        {
            static void (*handler)(void *) = NULL;
            return handler;
        }
    };

    template <size_t LedCount,
              size_t ChunkLeds = 16,
              uint32_t DataPin = PC6,
              uint32_t SpiRemapBits = 0>
    class Ws2812SpiDma
    {
    public:
        static_assert(LedCount > 0, "LedCount must be positive");
        static_assert(ChunkLeds >= 4, "ChunkLeds must be at least 4");
        static_assert((ChunkLeds % 4) == 0, "ChunkLeds must be divisible by 4");

        static constexpr size_t kPixelCount = LedCount;
        static constexpr uint32_t kDataPin = DataPin;

        void begin()
        {
            if (initialized_)
            {
                return;
            }

            initialized_ = true;
            clear();
            Ws2812SpiDmaInterruptRouter::bind(this, handleInterruptThunk);

            RCC->AHBPCENR |= RCC_AHBPeriph_DMA1;
            RCC->APB2PCENR |= RCC_APB2Periph_AFIO | RCC_APB2Periph_SPI1;

            AFIO->PCFR1 &= ~AFIO_PCFR1_SPI1_RM;
            AFIO->PCFR1 |= SpiRemapBits;

            funPinMode(DataPin, GPIO_Speed_10MHz | GPIO_CNF_OUT_PP_AF);

            SPI1->CTLR1 = SPI_NSS_Soft | SPI_CPHA_1Edge | SPI_CPOL_Low |
                          SPI_DataSize_16b | SPI_Mode_Master |
                          SPI_Direction_1Line_Tx | (3U << 3U);
            SPI1->CTLR2 = SPI_CTLR2_TXDMAEN;
            SPI1->CTLR1 |= CTLR1_SPE_Set;
            SPI1->DATAR = 0;

            DMA1_Channel3->PADDR = (uint32_t)&SPI1->DATAR;
            DMA1_Channel3->MADDR = (uint32_t)dma_buffer_;
            DMA1_Channel3->CNTR = 0;
            DMA1_Channel3->CFGR =
                DMA_M2M_Disable |
                DMA_Priority_VeryHigh |
                DMA_MemoryDataSize_HalfWord |
                DMA_PeripheralDataSize_HalfWord |
                DMA_MemoryInc_Enable |
                DMA_Mode_Normal |
                DMA_DIR_PeripheralDST |
                DMA_IT_TC |
                DMA_IT_HT;

            NVIC_EnableIRQ(DMA1_Channel3_IRQn);
            DMA1_Channel3->CFGR |= DMA_CFGR1_EN;
        }

        bool busy() const
        {
            return in_use_;
        }

        void clear()
        {
            for (size_t index = 0; index < LedCount; ++index)
            {
                colors_[index] = 0;
            }
        }

        void setRgb(size_t index, uint8_t red, uint8_t green, uint8_t blue)
        {
            if (index >= LedCount)
            {
                return;
            }

            colors_[index] = packRgb(red, green, blue);
        }

        void setGrb(size_t index, uint8_t green, uint8_t red, uint8_t blue)
        {
            if (index >= LedCount)
            {
                return;
            }

            colors_[index] = packGrb(green, red, blue);
        }

        void setPackedGrb(size_t index, uint32_t packed_grb)
        {
            if (index >= LedCount)
            {
                return;
            }

            colors_[index] = packed_grb & 0x00FFFFFFUL;
        }

        uint32_t packedGrb(size_t index) const
        {
            return index < LedCount ? colors_[index] : 0;
        }

        bool show(size_t count = LedCount)
        {
            if (!initialized_ || in_use_ || count > LedCount)
            {
                return false;
            }

            __disable_irq();
            in_use_ = true;
            DMA1_Channel3->CFGR &= ~DMA_Mode_Circular;
            DMA1_Channel3->CNTR = 0;
            DMA1_Channel3->MADDR = (uint32_t)dma_buffer_;
            __enable_irq();

            active_led_count_ = static_cast<int>(count);
            led_place_ = -kResetPeriodLeds;

            fillBufferSection(dma_buffer_, kDmaBufferLength, false);
            DMA1_Channel3->CNTR = kDmaBufferLength;
            DMA1_Channel3->CFGR |= DMA_Mode_Circular;
            return true;
        }

        static constexpr uint32_t packRgb(uint8_t red, uint8_t green, uint8_t blue)
        {
            return packGrb(green, red, blue);
        }

        static constexpr uint32_t packGrb(uint8_t green, uint8_t red, uint8_t blue)
        {
            return (static_cast<uint32_t>(green) << 16U) |
                   (static_cast<uint32_t>(red) << 8U) |
                   static_cast<uint32_t>(blue);
        }

    private:
        static constexpr int kResetPeriodLeds = 2;
        static constexpr size_t kWordsPerLed = 6;
        static constexpr size_t kDmaBufferLength = (ChunkLeds / 2U) * kWordsPerLed;

        static void handleInterruptThunk(void *context)
        {
            Ws2812SpiDma *driver = static_cast<Ws2812SpiDma *>(context);
            if (driver != NULL)
            {
                driver->handleInterrupt();
            }
        }

        void handleInterrupt()
        {
            volatile int interrupt_flags = DMA1->INTFR;
            do
            {
                DMA1->INTFCR = DMA1_IT_GL3;

                if ((interrupt_flags & DMA1_IT_HT3) != 0)
                {
                    fillBufferSection(dma_buffer_, kDmaBufferLength / 2U, true);
                }

                if ((interrupt_flags & DMA1_IT_TC3) != 0)
                {
                    fillBufferSection(dma_buffer_ + (kDmaBufferLength / 2U),
                                      kDmaBufferLength / 2U,
                                      false);
                }

                interrupt_flags = DMA1->INTFR;
            } while ((interrupt_flags & DMA1_IT_GL3) != 0);
        }

        void fillBufferSection(uint16_t *buffer, size_t word_count, bool transfer_complete_event)
        {
            static const uint16_t kBitQuartets[16] = {
                0b1000100010001000, 0b1000100010001110,
                0b1000100011101000, 0b1000100011101110,
                0b1000111010001000, 0b1000111010001110,
                0b1000111011101000, 0b1000111011101110,
                0b1110100010001000, 0b1110100010001110,
                0b1110100011101000, 0b1110100011101110,
                0b1110111010001000, 0b1110111010001110,
                0b1110111011101000, 0b1110111011101110,
            };

            uint16_t *cursor = buffer;
            uint16_t *end = buffer + word_count;
            int place = led_place_;
            const int led_count = active_led_count_;

            while (place < 0 && cursor != end)
            {
                for (size_t index = 0; index < kWordsPerLed && cursor != end; ++index)
                {
                    *cursor++ = 0;
                }
                ++place;
            }

            while (cursor != end)
            {
                if (place >= led_count)
                {
                    while (cursor != end)
                    {
                        *cursor++ = 0;
                    }

                    if (transfer_complete_event)
                    {
                        if (place == led_count)
                        {
                            DMA1_Channel3->CFGR &= ~DMA_Mode_Circular;
                            in_use_ = false;
                        }
                        ++place;
                    }

                    break;
                }

                const uint32_t color = colors_[place++];
                cursor[0] = kBitQuartets[(color >> 20U) & 0x0FU];
                cursor[1] = kBitQuartets[(color >> 16U) & 0x0FU];
                cursor[2] = kBitQuartets[(color >> 12U) & 0x0FU];
                cursor[3] = kBitQuartets[(color >> 8U) & 0x0FU];
                cursor[4] = kBitQuartets[(color >> 4U) & 0x0FU];
                cursor[5] = kBitQuartets[color & 0x0FU];
                cursor += kWordsPerLed;
            }

            led_place_ = place;
        }

        bool initialized_ = false;
        volatile bool in_use_ = false;
        volatile int active_led_count_ = 0;
        volatile int led_place_ = 0;
        uint32_t colors_[LedCount] = {};
        uint16_t dma_buffer_[kDmaBufferLength] = {};
    };
} // namespace ch32m007e8u6

extern "C" void DMA1_Channel3_IRQHandler(void) __attribute__((interrupt));

extern "C" void DMA1_Channel3_IRQHandler(void)
{
    ch32m007e8u6::Ws2812SpiDmaInterruptRouter::handleInterrupt();
}