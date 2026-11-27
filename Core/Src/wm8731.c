/**
  ******************************************************************************
  * @file    wm8731.c
  * @brief   WM8731 audio codec control driver (I2C).
  *          source: [WM8731] datasheet (register map, control interface)
  ******************************************************************************
  */
#include "wm8731.h"

#define WM8731_I2C_ADDR (0x1A << 1)

#define WM8731_REG_LLINEIN      0x00
#define WM8731_REG_RLINEIN      0x01
#define WM8731_REG_LHPOUT       0x02
#define WM8731_REG_RHPOUT       0x03
#define WM8731_REG_ANALOG_PATH  0x04
#define WM8731_REG_DIGITAL_PATH 0x05
#define WM8731_REG_PWR_DOWN     0x06
#define WM8731_REG_DIGITAL_IF   0x07
#define WM8731_REG_SAMPLING     0x08
#define WM8731_REG_ACTIVE       0x09
#define WM8731_REG_RESET        0x0F

static HAL_StatusTypeDef WM8731_WriteReg(I2C_HandleTypeDef *hi2c, uint8_t reg, uint16_t data)
{
    uint8_t bytes[2];
    bytes[0] = (reg << 1) | ((data >> 8) & 0x01);
    bytes[1] = data & 0xFF;
    return HAL_I2C_Master_Transmit(hi2c, WM8731_I2C_ADDR, bytes, 2, 100);
}

HAL_StatusTypeDef WM8731_SyncInit(I2C_HandleTypeDef *hi2c)
{
	HAL_StatusTypeDef st;
	 st = WM8731_WriteReg(hi2c, WM8731_REG_ACTIVE, 0x001);
	     if (st != HAL_OK) return st;
	 HAL_Delay(100);
	 return HAL_OK;
}

/* Line-in L+R (LRINBOTH), unmute. vol: 0x00 = -34.5 dB .. 0x17 = 0 dB .. 0x1F = +12 dB, 1.5 dB steps. */
HAL_StatusTypeDef WM8731_SetLineInVolume(I2C_HandleTypeDef *hi2c, uint8_t vol)
{
    return WM8731_WriteReg(hi2c, WM8731_REG_LLINEIN, 0x100 | (vol & 0x1F));
}

/* Headphone out L+R (LRHPBOTH), zero-cross (LZCEN), volume 0x79 + db (0x79 = 0 dB, 1 dB steps). */
HAL_StatusTypeDef WM8731_SetHeadphoneVolume(I2C_HandleTypeDef *hi2c, int8_t db)
{
    return WM8731_WriteReg(hi2c, WM8731_REG_LHPOUT, 0x100 | 0x80 | (0x79 + db));
}

HAL_StatusTypeDef WM8731_Init(I2C_HandleTypeDef *hi2c)
{
    HAL_StatusTypeDef st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_RESET, 0x000);
    if (st != HAL_OK) return st;
    HAL_Delay(5); 

    st = WM8731_WriteReg(hi2c, WM8731_REG_PWR_DOWN, 0x000);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_LLINEIN, 0x10F);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_LHPOUT, 0x1F9);
    if (st != HAL_OK) return st;
    st = WM8731_WriteReg(hi2c, WM8731_REG_RHPOUT, 0x1F9);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_ANALOG_PATH, 0x012);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_DIGITAL_PATH, 0x000);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_DIGITAL_IF, 0x042);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_SAMPLING, 0x000);
    if (st != HAL_OK) return st;

    st = WM8731_WriteReg(hi2c, WM8731_REG_PWR_DOWN, 0x000);
    if (st != HAL_OK) return st;
    HAL_Delay(100);

    return HAL_OK;
}
