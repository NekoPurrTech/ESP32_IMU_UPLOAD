#include "nvs_flash.h"
#include "esp_log.h"
#include "network.h"
#include "tcp_uploader.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "main";

// 六轴数据结构
typedef struct {
    double accel_x, accel_y, accel_z;
    double gyro_x, gyro_y, gyro_z;
} imu_6axis_t;

void read_imu_6axis(imu_6axis_t *imu)
{
    static double t = 0;
    t += 0.01;
    
    imu->accel_x = 0.0 + 0.1 * sin(t);
    imu->accel_y = 0.0 + 0.1 * cos(t);
    imu->accel_z = 1.0 + 0.05 * sin(2*t);
    imu->gyro_x = 0.5 * sin(3*t);
    imu->gyro_y = 0.3 * cos(2*t);
    imu->gyro_z = 0.1 * sin(t);
}

void data_generator_task(void *pvParameters)
{
    uint8_t data[128];
    // ========== 删除未使用的 counter 变量 ==========
    imu_6axis_t imu;

    while (1) {
        read_imu_6axis(&imu);
        
        // 每组数据以换行符结尾，便于解析
        int len = snprintf((char *)data, sizeof(data), 
            "%.6lf,%.6lf,%.6lf,%.6lf,%.6lf,%.6lf\n",
            imu.accel_x, imu.accel_y, imu.accel_z,
            imu.gyro_x, imu.gyro_y, imu.gyro_z);

        if (len > 0) {
            tcp_uploader_send(data, (uint32_t)len);
        }

        // 100Hz 采样（10ms），每秒产生100组
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Starting 6-axis IMU uploader...");
    
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "Initializing WiFi...");
    ESP_ERROR_CHECK(wifi_init());
    ESP_ERROR_CHECK(wifi_connect_blocking());

    ESP_LOGI(TAG, "Starting TCP uploader...");
    ESP_ERROR_CHECK(tcp_uploader_start());

    xTaskCreate(data_generator_task, "imu_gen", 4096, NULL, 4, NULL);

    ESP_LOGI(TAG, "All systems running");
}