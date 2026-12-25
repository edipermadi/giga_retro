// The jack is wired to both channels of the DAC (A12 and A13). A timer and DMA
// feed them from a ring of samples, without interrupts.
#include "audio.h"

#ifdef ARDUINO
#include <Arduino.h>

#include <stm32h7xx_hal.h>

namespace {

constexpr uint32_t kSize = 8192; // a quarter of a second
constexpr uint32_t kSilence = 2048u << 16 | 2048u;

// One word holds a 12-bit sample for each channel. Aligned to cache lines.
uint32_t ring[kSize] __attribute__((aligned(32)));
DMA_HandleTypeDef dma;
bool running = false;
uint32_t latency;    // samples between writing and playing
uint32_t writeAt = 0;
uint32_t queued = 0; // samples not played yet
uint32_t lastPlayed = 0;

uint32_t playing() { return (kSize - __HAL_DMA_GET_COUNTER(&dma)) % kSize; }

void put(uint32_t from, uint32_t count) { // makes the DMA see them
    while (count) {
        const uint32_t n = min(count, kSize - from);
        const uint32_t start = uint32_t(&ring[from]) & ~31u, end = uint32_t(&ring[from + n]);
        SCB_CleanDCache_by_Addr(reinterpret_cast<uint32_t *>(start), int32_t(end - start));
        count -= n;
        from = 0;
    }
}

} // namespace

void audio::begin(uint32_t sampleRate) {
    for (uint32_t &v : ring) v = kSilence;
    put(0, kSize);
    latency = sampleRate / 16;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_DAC12_CLK_ENABLE();
    __HAL_RCC_TIM6_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();

    GPIO_InitTypeDef pins = {};
    pins.Pin = GPIO_PIN_4 | GPIO_PIN_5;
    pins.Mode = GPIO_MODE_ANALOG;
    HAL_GPIO_Init(GPIOA, &pins);

    dma.Instance = DMA1_Stream7;
    dma.Init.Request = DMA_REQUEST_DAC1_CH1;
    dma.Init.Direction = DMA_MEMORY_TO_PERIPH;
    dma.Init.PeriphInc = DMA_PINC_DISABLE;
    dma.Init.MemInc = DMA_MINC_ENABLE;
    dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_WORD;
    dma.Init.MemDataAlignment = DMA_MDATAALIGN_WORD;
    dma.Init.Mode = DMA_CIRCULAR;
    dma.Init.Priority = DMA_PRIORITY_HIGH;
    dma.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(&dma) != HAL_OK) return;
    if (HAL_DMA_Start(&dma, uint32_t(ring), uint32_t(&DAC1->DHR12RD), kSize) != HAL_OK) return;

    // Timer 6 triggers both channels (trigger 5); channel 1 asks for the data.
    DAC1->DHR12RD = kSilence;
    DAC1->CR = 5u << DAC_CR_TSEL1_Pos | DAC_CR_TEN1 | DAC_CR_DMAEN1 | 5u << DAC_CR_TSEL2_Pos | DAC_CR_TEN2;
    DAC1->CR |= DAC_CR_EN1 | DAC_CR_EN2;

    // Timers run at twice the bus clock whenever the bus is divided.
    const bool divided = (RCC->D2CFGR & RCC_D2CFGR_D2PPRE1) != 0;
    const uint32_t clock = HAL_RCC_GetPCLK1Freq() * (divided ? 2 : 1);
    TIM6->PSC = 0;
    TIM6->ARR = (clock + sampleRate / 2) / sampleRate - 1;
    TIM6->CR2 = TIM_CR2_MMS_1; // a trigger at each overflow
    TIM6->CR1 = TIM_CR1_CEN;
    running = true;
}

void audio::write(const int16_t *samples, size_t count) {
    if (!running) return;
    const uint32_t now = playing(), played = (now - lastPlayed) % kSize;
    for (uint32_t i = 0; i < played; i++) ring[(lastPlayed + i) % kSize] = kSilence;
    put(lastPlayed, played);
    lastPlayed = now;
    queued = queued > played ? queued - played : 0;
    if (!count) return;

    if (!queued || queued > kSize / 2) { // starting, or out of step
        for (uint32_t &v : ring) v = kSilence;
        put(0, kSize);
        queued = latency;
        writeAt = (now + latency) % kSize;
    }
    count = min(count, size_t(kSize - 1 - queued));
    const uint32_t from = writeAt;
    for (size_t i = 0; i < count; i++) {
        const uint32_t v = uint32_t(2048 + samples[i] / 16);
        ring[writeAt] = v << 16 | v;
        writeAt = (writeAt + 1) % kSize;
    }
    put(from, count);
    queued += count;
}
#endif
