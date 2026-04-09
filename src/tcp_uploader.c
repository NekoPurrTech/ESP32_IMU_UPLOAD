#include "tcp_uploader.h"
#include "esp_log.h"
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include <errno.h>
#include <fcntl.h>

#define TAG "tcp_uploader"

// 环形缓冲区
typedef struct {
    uint8_t buffer[RING_BUFFER_SIZE];
    volatile uint32_t write_idx;
    volatile uint32_t read_idx;
    volatile uint32_t data_count;
} ring_buffer_t;

static ring_buffer_t s_ringbuf;
static int s_sock = -1;
static bool s_running = false;
static uint32_t s_sequence = 0;

static uint32_t ringbuf_available(void)
{
    uint32_t write = s_ringbuf.write_idx;
    uint32_t read = s_ringbuf.read_idx;
    return (write >= read) ? (write - read) : (RING_BUFFER_SIZE - read + write);
}

static uint32_t ringbuf_free(void)
{
    return RING_BUFFER_SIZE - ringbuf_available() - 1;
}

static void ringbuf_write(const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        s_ringbuf.buffer[(s_ringbuf.write_idx + i) % RING_BUFFER_SIZE] = data[i];
    }
    s_ringbuf.write_idx = (s_ringbuf.write_idx + len) % RING_BUFFER_SIZE;
    s_ringbuf.data_count++;
}

// 批量读取数据（简化版，直接读取指定字节数）
static uint32_t ringbuf_read(uint8_t *out, uint32_t len)
{
    uint32_t available = ringbuf_available();
    uint32_t to_read = (available < len) ? available : len;
    for (uint32_t i = 0; i < to_read; i++) {
        out[i] = s_ringbuf.buffer[(s_ringbuf.read_idx + i) % RING_BUFFER_SIZE];
    }
    s_ringbuf.read_idx = (s_ringbuf.read_idx + to_read) % RING_BUFFER_SIZE;
    return to_read;
}

static int tcp_connect(void)
{
    struct sockaddr_in dest_addr;
    inet_pton(AF_INET, TCP_SERVER_IP, &dest_addr.sin_addr);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(TCP_SERVER_PORT);

    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (sock < 0) {
        ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
        return -1;
    }

    int flags = fcntl(sock, F_GETFL, 0);
    fcntl(sock, F_SETFL, flags | O_NONBLOCK);

    int nodelay = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));

    int err = connect(sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr));
    if (err != 0 && errno != EINPROGRESS) {
        ESP_LOGE(TAG, "Socket connect failed: errno %d", errno);
        close(sock);
        return -1;
    }

    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "Connected to %s:%d", TCP_SERVER_IP, TCP_SERVER_PORT);
    return sock;
}

static void tcp_uploader_task(void *pvParameters)
{
    uint8_t packet[TCP_BUFFER_SIZE];
    TickType_t last_wake = xTaskGetTickCount();

    while (s_running) {
        // 精确周期控制：1000ms (1Hz)
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SEND_INTERVAL_MS));

        // 读取数据（尽量读取 BATCH_SIZE 组，约 100 * 80B = 8KB）
        uint32_t target_len = TCP_BUFFER_SIZE - 100;  // 预留帧头空间
        uint32_t len = ringbuf_read(packet + 50, target_len);  // 预留50字节帧头
        
        if (len == 0) {
            ESP_LOGW(TAG, "No data to send");
            continue;
        }

        // 构建帧头（简化文本格式）
        int header_len = snprintf((char *)packet, 50, 
                                  "FRAME,SEQ:%" PRIu32 ",LEN:%" PRIu32 "\n",
                                  s_sequence++, len);
        
        // 总长度 = 帧头 + 数据
        uint32_t total_len = header_len + len;
        
        // 添加帧尾标记
        total_len += snprintf((char *)packet + total_len, 10, "END\n");

        // 确保连接
        if (s_sock < 0) {
            s_sock = tcp_connect();
            if (s_sock < 0) continue;
        }

        // 发送数据
        uint32_t sent_total = 0;
        while (sent_total < total_len) {
            ssize_t sent = send(s_sock, packet + sent_total, 
                               total_len - sent_total, MSG_DONTWAIT);
            if (sent < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                    continue;
                }
                ESP_LOGE(TAG, "Send failed: errno %d", errno);
                close(s_sock);
                s_sock = -1;
                break;
            }
            sent_total += sent;
        }

        // ========== 修正格式字符串，全部使用 PRIu32 ==========
        ESP_LOGI(TAG, "Sent frame #%" PRIu32 ", bytes: %" PRIu32 "/%" PRIu32,
                 s_sequence - 1, sent_total, total_len);
    }

    if (s_sock >= 0) {
        close(s_sock);
    }
    vTaskDelete(NULL);
}

esp_err_t tcp_uploader_start(void)
{
    s_running = true;
    s_ringbuf.write_idx = 0;
    s_ringbuf.read_idx = 0;
    s_ringbuf.data_count = 0;
    s_sequence = 0;

    xTaskCreate(tcp_uploader_task, "tcp_uploader", 32768, NULL, 5, NULL);
    ESP_LOGI(TAG, "TCP uploader started, 1Hz, batch:%d", BATCH_SIZE);
    return ESP_OK;
}

bool tcp_uploader_send(const uint8_t *data, uint32_t len)
{
    if (ringbuf_free() < len) {
        // 修正格式字符串
        ESP_LOGW(TAG, "Ring buffer full, dropping %" PRIu32 " bytes", len);
        return false;
    }
    ringbuf_write(data, len);
    return true;
}