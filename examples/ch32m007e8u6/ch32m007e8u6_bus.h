#pragma once

#include "ch32fun.h"

#include <stdint.h>

#include "UanBus.h"

namespace ch32m007e8u6
{
    constexpr uint32_t kMicrosecondsPerSecond = 1000000UL;
    constexpr uint32_t kSysTickDivisor = 1U;
    constexpr uint32_t kSysTickTicksPerMicrosecond =
        FUNCONF_SYSTEM_CORE_CLOCK / (kSysTickDivisor * kMicrosecondsPerSecond);

    constexpr uint32_t kLedPin = PD0;
    constexpr uint32_t kRs485ReceiverEnablePin = PC0;
    constexpr uint32_t kRs485DriverEnablePin = PC1;
    constexpr uint32_t kBusRxPin = PA2;
    constexpr uint32_t kBusTxPin = PA3;
    constexpr uint32_t kWs2812DataPin = PC6;
    constexpr uint32_t kStripPowerEnablePin = PD4;

    class Ch32Usart2
    {
    public:
        void begin() const
        {
            RCC->APB2PCENR |= RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOA;
            RCC->APB2PCENR |= RCC_APB2Periph_USART2;
            AFIO->PCFR1 &= ~AFIO_PCFR1_USART2_RM;

            funPinMode(kBusTxPin, GPIO_Speed_10MHz | GPIO_CNF_OUT_PP_AF);
            funPinMode(kBusRxPin, GPIO_CFGLR_IN_PUPD);
            funDigitalWrite(kBusRxPin, FUN_HIGH);

            USART2->CTLR1 = USART_WordLength_8b | USART_Parity_No | USART_Mode_Tx | USART_Mode_Rx;
            USART2->CTLR2 = USART_StopBits_1;
            USART2->CTLR3 = USART_HardwareFlowControl_None;
            USART2->BRR = computeBrr(2500000UL);
            USART2->STATR = static_cast<uint16_t>(~USART_FLAG_TC);
            USART2->CTLR1 |= CTLR1_UE_Set;
        }

        size_t write(const uint8_t *data, size_t length)
        {
            if (data == NULL)
            {
                return 0;
            }

            for (size_t index = 0; index < length; ++index)
            {
                while ((USART2->STATR & USART_STATR_TXE) == 0)
                {
                }

                USART2->DATAR = data[index];
            }

            return length;
        }

        size_t readBytes(uint8_t *buffer, size_t length)
        {
            if (buffer == NULL)
            {
                return 0;
            }

            size_t count = 0;
            while (count < length && (USART2->STATR & USART_STATR_RXNE) != 0)
            {
                buffer[count++] = static_cast<uint8_t>(USART2->DATAR & USART_DATAR_DR);
            }

            return count;
        }

        int available()
        {
            return (USART2->STATR & USART_STATR_RXNE) != 0 ? 1 : 0;
        }

        void flush()
        {
            while ((USART2->STATR & USART_STATR_TC) == 0)
            {
            }
        }

    private:
        static uint32_t computeBrr(uint32_t baud_rate)
        {
            return (FUNCONF_SYSTEM_CORE_CLOCK + (baud_rate / 2U)) / baud_rate;
        }
    };

    class Ch32Rs485Gpio
    {
    public:
        Ch32Rs485Gpio(uint32_t receiver_enable_pin, uint32_t driver_enable_pin)
            : receiver_enable_pin_(receiver_enable_pin),
              driver_enable_pin_(driver_enable_pin),
              random_state_(1)
        {
        }

        void setTxState(bool enabled)
        {
            funDigitalWrite(driver_enable_pin_, enabled ? FUN_HIGH : FUN_LOW);
        }

        void setRxState(bool enabled)
        {
            funDigitalWrite(receiver_enable_pin_, enabled ? FUN_LOW : FUN_HIGH);
        }

        uint32_t micros() const
        {
            return SysTick->CNT / kSysTickTicksPerMicrosecond;
        }

        void delayMicroseconds(uint32_t duration_us) const
        {
            Delay_Us(duration_us);
        }

        void randomSeed(unsigned long seed) const
        {
            random_state_ = seed != 0UL ? static_cast<uint32_t>(seed) : 1U;
        }

        long random(long upper_bound) const
        {
            if (upper_bound <= 0)
            {
                return 0;
            }

            random_state_ = random_state_ * 1664525UL + 1013904223UL;
            return static_cast<long>(random_state_ % static_cast<uint32_t>(upper_bound));
        }

    private:
        uint32_t receiver_enable_pin_;
        uint32_t driver_enable_pin_;
        mutable uint32_t random_state_;
    };

    using Ch32BusEngine = uan::UanBusT<2500000, Ch32Usart2, Ch32Rs485Gpio, 512>;

    class Ch32Bus : public uan::UanBusCallbackFacadeT<Ch32BusEngine>
    {
    public:
        using Base = uan::UanBusCallbackFacadeT<Ch32BusEngine>;
        using Frame = typename Base::Frame;

        using Base::available;
        using Base::BaudRate;
        using Base::BroadcastId;
        using Base::IdentifierBytes;
        using Base::MaxPayloadSize;
        using Base::nodeId;
        using Base::onReceive;
        using Base::poll;
        using Base::receive;
        using Base::send;
        using Base::setNodeId;

        Ch32Bus(uint8_t node_id,
                Ch32Usart2 &serial,
                uint32_t receiver_enable_pin,
                uint32_t driver_enable_pin)
            : Base(node_id,
                   serial,
                   Ch32Rs485Gpio(receiver_enable_pin, driver_enable_pin))
        {
        }
    };

    using Discovery = uan::Discovery<Ch32Bus>;

    inline uint32_t millisNow()
    {
        return SysTick->CNT / (kSysTickTicksPerMicrosecond * 1000UL);
    }

    inline bool hasElapsed(uint32_t now_ms, uint32_t since_ms, unsigned long interval_ms)
    {
        return static_cast<uint32_t>(now_ms - since_ms) >= interval_ms;
    }

    inline void setupPins()
    {
        funGpioInitAll();

        funPinMode(kLedPin, GPIO_CFGLR_OUT_10Mhz_PP);
        funPinMode(kRs485ReceiverEnablePin, GPIO_CFGLR_OUT_10Mhz_PP);
        funPinMode(kRs485DriverEnablePin, GPIO_CFGLR_OUT_10Mhz_PP);
        funPinMode(kStripPowerEnablePin, GPIO_CFGLR_OUT_10Mhz_PP);

        funDigitalWrite(kLedPin, FUN_LOW);
        funDigitalWrite(kRs485ReceiverEnablePin, FUN_LOW);
        funDigitalWrite(kRs485DriverEnablePin, FUN_LOW);
        funDigitalWrite(kStripPowerEnablePin, FUN_LOW);
    }
} // namespace ch32m007e8u6