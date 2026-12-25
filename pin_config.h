/*
 * @Description: T-2CAN pin map
 * @Author: LILYGO_L
 * @Date: 2023-06-05 13:01:59
 * @LastEditTime: 2026-09-15
 */
#pragma once

#if defined(BOARD_WAVESHARE_S3_CAN_2CH)
// Waveshare ESP32-S3-CAN-2CH (official WS_GPIO.h / WS_XL2515.cpp, 16 MHz crystal)
#define T2CAN_BOARD_ID "WAVESHARE_2CAN"
#define T2CAN_BOARD_NAME "Waveshare-2CAN"
#define T2CAN_BOARD_REQUIRE_TAG 1

// CAN B / ESP32-S3 TWAI (CH1)
#define CAN_TX 15
#define CAN_RX 16

// Shared SPI pins (CH2 XL2515 / MCP2515-compatible)
#define SPI_SCLK 21
#define SPI_MOSI 41
#define SPI_MISO 42

// CAN A / XL2515 (MCP2515-compatible, software SPI reset; no hardware RST GPIO)
#define MCP2515_CS 17
#define MCP2515_INT 18
#define MCP2515_SCLK SPI_SCLK
#define MCP2515_MOSI SPI_MOSI
#define MCP2515_MISO SPI_MISO
#define MCP2515_RST -1
#else
// Default: LilyGO T-2CAN / Tesla-2CAN V2 (ESP32-S3, 16 MHz crystal)
#define T2CAN_BOARD_ID "LILYGO_T2CAN_V2"
#define T2CAN_BOARD_NAME "LilyGO-T2CAN-V2"
#define T2CAN_BOARD_REQUIRE_TAG 0

// CAN B / ESP32-S3 TWAI
#define CAN_TX 7
#define CAN_RX 6

// Shared SPI pins
#define SPI_SCLK 12
#define SPI_MOSI 11
#define SPI_MISO 13

// CAN A / MCP2515
#define MCP2515_CS 10
#define MCP2515_SCLK SPI_SCLK
#define MCP2515_MOSI SPI_MOSI
#define MCP2515_MISO SPI_MISO
#define MCP2515_RST 9
#endif
