#ifndef TCP_UPLOADER_H
#define TCP_UPLOADER_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// TCP 配置
#define TCP_SERVER_IP   "172.20.10.3"
#define TCP_SERVER_PORT 3333
#define RING_BUFFER_SIZE    65536   // 64KB 环形缓冲（容纳多秒数据）
#define TCP_BUFFER_SIZE     8192    // 8KB 发送缓冲（容纳 100 组字符串数据）
#define SEND_INTERVAL_MS    1000    // 1Hz 发送频率
#define BATCH_SIZE          100     // 每次发送 100 组数据
#define TARGET_RATE_BPS 8192


// 初始化并开始 TCP 上传任务
esp_err_t tcp_uploader_start(void);

// 向发送队列写入数据
bool tcp_uploader_send(const uint8_t *data, uint32_t len);

#endif