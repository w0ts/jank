/* SPDX-License-Identifier: GPL-3.0-only */
/* The few ESP-IDF and FreeRTOS pieces that ESP-IDF's hcd_dwc.c and usb_private.c use, for a host build of them
 * (tests/test_hcd_ctrlchan.c). One thread stands for every task and the USB interrupt: the interrupt runs only when the
 * "task" is outside the HCD's critical section (stub_hcd.c checks it), from the places a real task would block
 * (vTaskDelay, ulTaskNotifyTake) or from the test itself. */
#ifndef STUB_ESP_H
#define STUB_ESP_H
#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* sdkconfig: ESP32-S3, the Kconfig defaults of the usb component */
#define CONFIG_IDF_TARGET_LINUX 0
#define CONFIG_USB_HOST_DEBOUNCE_DELAY_MS 250
#define CONFIG_USB_HOST_RESET_HOLD_MS 30
#define CONFIG_USB_HOST_RESET_RECOVERY_MS 30
#define CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED 1
#define SOC_USB_OTG_PERIPH_NUM 1

#define IRAM_ATTR
#define BIT(n) (1UL << (n))
#define ESP_STATIC_ASSERT _Static_assert

/* esp_err */
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
const char *esp_err_to_name(esp_err_t e);

/* esp_log: counted, not printed (the test checks the "No more HCD channels" error through the count) */
void stub_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
#define ESP_LOGE(tag, ...) stub_log('E', tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) stub_log('W', tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) stub_log('I', tag, __VA_ARGS__)
#define ESP_LOGD(tag, ...) stub_log('D', tag, __VA_ARGS__)

/* FreeRTOS */
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef void *TaskHandle_t;
typedef void *SemaphoreHandle_t;
#define pdTRUE 1
#define pdFALSE 0
#define portMAX_DELAY 0xffffffffu
#define configTICK_RATE_HZ 1000u
#define pdMS_TO_TICKS(ms) ((TickType_t)(((uint64_t)(ms) * configTICK_RATE_HZ) / 1000u))
#define portYIELD_FROM_ISR() ((void)0)
TaskHandle_t xTaskGetCurrentTaskHandle(void);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
void vTaskNotifyGiveFromISR(TaskHandle_t t, BaseType_t *woken);
BaseType_t xTaskNotifyGive(TaskHandle_t t);
void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount(void);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
void vSemaphoreDelete(SemaphoreHandle_t s);
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t wait);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
void esp_rom_delay_us(uint32_t us);

/* critical sections: depth checked (the HCD never nests them, and its interrupt never runs inside one) */
typedef struct { int depth; } stub_lock_t;
#define DEFINE_CRIT_SECTION_LOCK_STATIC(name) static stub_lock_t name
void stub_enter(stub_lock_t *l, int isr);
void stub_exit(stub_lock_t *l, int isr);
#define esp_os_enter_critical(l) stub_enter((l), 0)
#define esp_os_exit_critical(l) stub_exit((l), 0)
#define esp_os_enter_critical_isr(l) stub_enter((l), 1)
#define esp_os_exit_critical_isr(l) stub_exit((l), 1)

/* heap_caps */
#define MALLOC_CAP_DMA (1u << 3)
#define MALLOC_CAP_INTERNAL (1u << 11)
#define MALLOC_CAP_SPIRAM (1u << 10)
#define MALLOC_CAP_DEFAULT (1u << 12)
#define MALLOC_CAP_CACHE_ALIGNED (1u << 19)
void *heap_caps_aligned_calloc(size_t align, size_t n, size_t size, uint32_t caps);
void *heap_caps_calloc(size_t n, size_t size, uint32_t caps);
void *heap_caps_malloc(size_t size, uint32_t caps);
void heap_caps_free(void *p);

/* cache (the S3 has no L1 cache over internal memory: the HCD's syncs are empty) */
esp_err_t esp_cache_get_alignment(uint32_t heap_caps, size_t *out_alignment);
esp_err_t esp_cache_msync(void *addr, size_t size, int flags);
#define ESP_CACHE_MSYNC_FLAG_DIR_M2C (1 << 1)
#define ESP_CACHE_MSYNC_FLAG_UNALIGNED (1 << 2)

/* interrupts: the handler is kept and run by stub_run_isr() */
typedef void *intr_handle_t;
typedef void (*intr_handler_t)(void *arg);
#define ESP_INTR_FLAG_LOWMED (1 << 1)
#define ESP_INTR_FLAG_INTRDISABLED (1 << 11)
esp_err_t esp_intr_alloc(int source, int flags, intr_handler_t handler, void *arg, intr_handle_t *ret_handle);
esp_err_t esp_intr_free(intr_handle_t h);
esp_err_t esp_intr_enable(intr_handle_t h);
esp_err_t esp_intr_disable(intr_handle_t h);

/* soc/usb_dwc_periph.h */
typedef struct {
    struct {
        const int irq;
        const int irq_2nd_cpu;
    } controllers[SOC_USB_OTG_PERIPH_NUM];
} usb_dwc_info_t;
extern const usb_dwc_info_t usb_dwc_info;

#endif
