// *******************************************************************************************
// *******************************************************************************************
//
//      Name :      clock.c
//      Purpose :   The time and date on the board : NTP, over the Ethernet socket
//      Date :      15th December 2026
//      Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
//
// *******************************************************************************************
// *******************************************************************************************
//
//      The ESP32-P4's own Ethernet controller, with the board's IP101 (the chip that drives
//      the cable), joined by RMII. The pins are from Olimex's schematic and demo : the data
//      pins are the ESP32-P4's usual ones, which are ESP-IDF's defaults.
//
//      It is all started by a task of its own, so the emulator never waits for it. With no
//      cable nothing more happens, until one is plugged in : then DHCP gives an address, and
//      SNTP asks the server for the time (and again every hour, to keep the ESP32's right).
//
// *******************************************************************************************
// *******************************************************************************************

#include <string.h>
#include <stdlib.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "clock_module.h"

#define PHY_ADDRESS         (1)                                                     // The IP101 on the management bus,
#define PHY_RESET_GPIO      (51)                                                    // its reset,
#define PHY_MDC_GPIO        (31)                                                    // and that bus.
#define PHY_MDIO_GPIO       (52)
#define RMII_CLOCK_GPIO     (50)                                                    // 50MHz, from the IP101.

#define TASK_STACK          (4096)
#define TASK_PRIORITY       (2)                                                     // Low, and on core 1 : the emulator has 0.
#define TASK_CORE           (1)

static char serverName[64];                                                         // (SNTP keeps a pointer to it.)
static volatile uint32_t timesSet = 0;
static volatile bool known = false;

/**
 * @brief      The server has answered (the ESP32's clock has been set). Only the first is
 *             counted : the hourly ones after it are small corrections, and passing them on
 *             would undo a time set on the Mindset.
 */
static void _CLKSynchronised(struct timeval *tv) {
    (void)tv;
    if (!known) {
        known = true;
        timesSet++;
        LOG("Clock : set from %s",serverName);
    }
}

/**
 * @brief      Ethernet events, for the log.
 */
static void _CLKEvent(void *arg,esp_event_base_t base,int32_t id,void *data) {
    (void)arg;
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) LOG("Ethernet : cable in");
    if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) LOG("Ethernet : cable out");
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        const ip_event_got_ip_t *got = (const ip_event_got_ip_t *)data;
        LOG("Ethernet : address " IPSTR,IP2STR(&got->ip_info.ip));
    }
}

/**
 * @brief      Start the Ethernet and SNTP.
 *
 * @return     ESP_OK, or what went wrong (then there is just no time from the network).
 */
static esp_err_t _CLKStartNetwork(void) {
    ESP_RETURN_ON_ERROR(esp_netif_init(),"clock","network");
    esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return e;                        // (Invalid state : there is one.)

    eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();                          // The ESP32's half,
    eth_esp32_emac_config_t emacConfig = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emacConfig.smi_gpio.mdc_num = PHY_MDC_GPIO;
    emacConfig.smi_gpio.mdio_num = PHY_MDIO_GPIO;
    emacConfig.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emacConfig.clock_config.rmii.clock_gpio = RMII_CLOCK_GPIO;
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emacConfig,&macConfig);
    eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();                          // and the IP101.
    phyConfig.phy_addr = PHY_ADDRESS;
    phyConfig.reset_gpio_num = PHY_RESET_GPIO;
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phyConfig);
    if (mac == NULL || phy == NULL) return ESP_ERR_NO_MEM;

    esp_eth_handle_t ethernet = NULL;
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac,phy);
    ESP_RETURN_ON_ERROR(esp_eth_driver_install(&config,&ethernet),"clock","driver");
    esp_netif_config_t netifConfig = ESP_NETIF_DEFAULT_ETH();                       // Its address comes from DHCP.
    esp_netif_t *netif = esp_netif_new(&netifConfig);
    if (netif == NULL) return ESP_ERR_NO_MEM;
    ESP_RETURN_ON_ERROR(esp_netif_attach(netif,esp_eth_new_netif_glue(ethernet)),"clock","attach");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(ETH_EVENT,ESP_EVENT_ANY_ID,_CLKEvent,NULL),"clock","events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT,IP_EVENT_ETH_GOT_IP,_CLKEvent,NULL),"clock","events");

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(serverName);             // It asks as soon as it can, and keeps
    sntp.sync_cb = _CLKSynchronised;                                                // trying until it is answered.
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&sntp),"clock","SNTP");
    return esp_eth_start(ethernet);
}

/**
 * @brief      The task : starts it all, and ends.
 */
static void _CLKTask(void *arg) {
    (void)arg;
    esp_err_t e = _CLKStartNetwork();
    if (e != ESP_OK) LOG("Ethernet : not started (%s)",esp_err_to_name(e));
    vTaskDelete(NULL);
}

/**
 * @brief      Start.
 *
 * @param[in]  zone    The time zone, as POSIX's TZ : GMT0BST,M3.5.0/1,M10.5.0 is the UK
 * @param[in]  server  The NTP server ; "" for none (the Ethernet isn't started)
 */
void CLKInitialise(const char *zone,const char *server) {
    setenv("TZ",zone,1);
    tzset();
    snprintf(serverName,sizeof(serverName),"%s",server);
    if (serverName[0] == '\0') return;
    if (xTaskCreatePinnedToCore(_CLKTask,"clock",TASK_STACK,NULL,TASK_PRIORITY,NULL,TASK_CORE) != pdPASS) {
        LOG("Clock : no memory for its task");
    }
}

/**
 * @brief      The local time.
 *
 * @param      local  Set to it
 *
 * @return     false if it isn't known (no network yet, and not set).
 */
bool CLKGetTime(struct tm *local) {
    if (!known) return false;
    time_t now = time(NULL);
    localtime_r(&now,local);
    return true;
}

uint32_t CLKTimesSet(void) { return timesSet; }

/**
 * @brief      Set the time (control.py's time command).
 *
 * @param[in]  utc   Seconds since 1970, UTC
 */
void CLKSetTime(uint32_t utc) {
    struct timeval tv = { .tv_sec = (time_t)utc,.tv_usec = 0 };
    settimeofday(&tv,NULL);
    known = true;
    timesSet++;
}
