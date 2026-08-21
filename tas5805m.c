#include "tas5805m.h"
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

/* ============================================================
 * TAS5805M REGISTERS
 * ============================================================ */
#define TAS_REG_PAGE               0x00
#define TAS_REG_RESET              0x01
#define TAS_REG_DEVICE_CTRL_1      0x02
#define TAS_REG_DEVICE_CTRL_2      0x03
#define TAS_REG_SIG_CH_CTRL        0x28
#define TAS_REG_SAP_CTRL_1         0x33
#define TAS_REG_SAP_CTRL_2         0x34
#define TAS_REG_FS_MON             0x37
#define TAS_REG_BCK_MON            0x38
#define TAS_REG_CLKDET_STATUS      0x39
#define TAS_REG_DIGITAL_VOLUME     0x4C
#define TAS_REG_ANALOG_BW          0x53
#define TAS_REG_ANALOG_GAIN        0x54
#define TAS_REG_RESERVED_46        0x46
#define TAS_REG_RESERVED_60        0x60
#define TAS_REG_RESERVED_61        0x61
#define TAS_REG_RESERVED_7D        0x7D
#define TAS_REG_RESERVED_7E        0x7E
#define TAS_REG_CHAN_FAULT         0x70
#define TAS_REG_GLOBAL_FAULT1      0x71
#define TAS_REG_GLOBAL_FAULT2      0x72
#define TAS_REG_OT_WARNING         0x73
#define TAS_REG_FAULT_CLEAR        0x78
#define TAS_REG_BOOK               0x7F

/* ============================================================
 * PRIVATE VARIABLES
 * ============================================================ */
static I2C_HandleTypeDef *tas_i2c_handle = NULL;
static bool _tas_diag = false;
static uint8_t _tas_vol = 100;
static bool _tas_mono = false;

/* ============================================================
 * PRIVATE FUNCTIONS
 * ============================================================ */
static void TAS5805M_DecodeFaults(void);
static void TAS5805M_SetPageBook(uint8_t page, uint8_t book);
static uint8_t TAS5805M_ReadRegRaw(uint8_t reg);
static void TAS5805M_PrintAudioInterface(void);

/* ============================================================
 * INIT
 * ============================================================ */
void TAS5805M_Init(I2C_HandleTypeDef *hi2c, bool enable_diag, uint8_t volume_percent, bool is_mono)
{
    tas_i2c_handle = hi2c;
    _tas_diag = enable_diag;
    _tas_vol = volume_percent;
    _tas_mono = is_mono;
}

/* ============================================================
 * HARDWARE RESET
 * ============================================================ */
void TAS5805M_HardwareReset(GPIO_TypeDef *pdn_port, uint16_t pdn_pin)
{
    HAL_GPIO_WritePin(pdn_port, pdn_pin, GPIO_PIN_RESET);
    HAL_Delay(30);
    HAL_GPIO_WritePin(pdn_port, pdn_pin, GPIO_PIN_SET);
    HAL_Delay(100);
}

/* ============================================================
 * I2C DEVICE CHECK
 * ============================================================ */
uint8_t TAS5805M_CheckDevice(void)
{
    if (tas_i2c_handle == NULL) return 0;
    if (HAL_I2C_IsDeviceReady(tas_i2c_handle, TAS5805M_ADDR, 5, 100) == HAL_OK) return 1;
    return 0;
}

/* ============================================================
 * SET DEVICE STATE
 * ============================================================ */
void TAS5805M_SetState(uint8_t state)
{
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, state);
}

/* ============================================================
 * CLEAR FAULTS
 * ============================================================ */
void TAS5805M_ClearFaults(void)
{
    TAS5805M_WriteReg(TAS_REG_FAULT_CLEAR, 0x80);
    HAL_Delay(2);
}

/* ============================================================
 * PAGE / BOOK SELECT
 * ============================================================ */
static void TAS5805M_SetPageBook(uint8_t page, uint8_t book)
{
    TAS5805M_WriteReg(TAS_REG_PAGE, page);
    TAS5805M_WriteReg(TAS_REG_BOOK, book);
}

/* ============================================================
 * TAS5805M DSP / PROCESS-FLOW INITIALIZATION
 * ============================================================ */
void TAS5805M_InitDSP(void)
{
    HAL_StatusTypeDef status;

    if (_tas_diag) printf("[TAS5805M] Starting DSP Initialization...\r\n");

    /* STEP 1 */
    TAS5805M_SetPageBook(0x00, 0x00);

    /* STEP 2 */
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, TAS5805M_STATE_HIZ);
    HAL_Delay(5);

    /* STEP 3 */
    status = TAS5805M_WriteReg(TAS_REG_RESET, 0x11);
    if (_tas_diag) {
        if (status == HAL_OK) printf("[TAS5805M] Reset Command OK\r\n");
        else printf("[TAS5805M] Reset Command FAILED\r\n");
    }
    HAL_Delay(5);

    /* STEP 4 */
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, TAS5805M_STATE_HIZ);
    HAL_Delay(5);

    /* STEP 5 */
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, TAS5805M_STATE_DEEP_SLEEP);
    TAS5805M_WriteReg(TAS_REG_RESERVED_46, 0x11);
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, TAS5805M_STATE_HIZ);
    TAS5805M_WriteReg(TAS_REG_RESERVED_61, 0x0B);
    TAS5805M_WriteReg(TAS_REG_RESERVED_60, 0x01);
    TAS5805M_WriteReg(TAS_REG_RESERVED_7D, 0x11);
    TAS5805M_WriteReg(TAS_REG_RESERVED_7E, 0xFF);

    /* STEP 6 */
    TAS5805M_WriteReg(TAS_REG_PAGE, 0x01);
    TAS5805M_WriteReg(0x51, 0x05);

    /* STEP 7 */
    TAS5805M_SetPageBook(0x00, 0x00);

    /* STEP 8: Board Type */
    // 0x04 = Stereo (Original Code), 0x05 = Mono
    uint8_t board_cfg = _tas_mono ? 0x05 : 0x04;
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_1, board_cfg);
    if (_tas_diag) printf("[TAS5805M] Board Type: %s (Reg 0x02 = 0x%02X)\r\n", _tas_mono ? "MONO" : "STEREO", board_cfg);

    /* STEP 9 */
    TAS5805M_WriteReg(TAS_REG_SIG_CH_CTRL, 0x00);

    /* STEP 10 */
    TAS5805M_WriteReg(TAS_REG_SAP_CTRL_1, 0x00);
    TAS5805M_WriteReg(TAS_REG_SAP_CTRL_2, 0x00);

    /* STEP 11: Volume */
    uint8_t vol_reg;
    if (_tas_vol == 0) {
        vol_reg = 0xFF; // Mute
    } else {
        // ????? ????? ?? ???? ?? ?? 77 ???? ????? ????? ????? ???? ??? ???? 0x60 ???
        uint8_t safe_vol = (_tas_vol > 100) ? 100 : _tas_vol;
        vol_reg = 255 - ((safe_vol * 207) / 100);
    }
    TAS5805M_WriteReg(TAS_REG_DIGITAL_VOLUME, vol_reg);
    if (_tas_diag) printf("[TAS5805M] Volume set to %d%% (Reg 0x4C = 0x%02X)\r\n", _tas_vol, vol_reg);

    /* STEP 12 & 13 */
    TAS5805M_WriteReg(TAS_REG_ANALOG_BW, 0x00);
    TAS5805M_WriteReg(TAS_REG_ANALOG_GAIN, 0x00);

    /* STEP 14 */
    TAS5805M_PrintAudioInterface();
    TAS5805M_WriteReg(TAS_REG_DEVICE_CTRL_2, TAS5805M_STATE_HIZ);
    HAL_Delay(5);
    
    if (_tas_diag) printf("[TAS5805M] DSP Initialization Completed!\r\n");
}

/* ============================================================
 * I2C WRITE
 * ============================================================ */
HAL_StatusTypeDef TAS5805M_WriteReg(uint8_t reg, uint8_t value)
{
    uint8_t data[2];
    if (tas_i2c_handle == NULL) return HAL_ERROR;
    data[0] = reg;
    data[1] = value;
    return HAL_I2C_Master_Transmit(tas_i2c_handle, TAS5805M_ADDR, data, 2, 100);
}

/* ============================================================
 * I2C READ
 * ============================================================ */
uint8_t TAS5805M_ReadReg(uint8_t reg)
{
    uint8_t value = 0;
    if (tas_i2c_handle == NULL) return 0;
    HAL_I2C_Mem_Read(tas_i2c_handle, TAS5805M_ADDR, reg, I2C_MEMADD_SIZE_8BIT, &value, 1, 100);
    return value;
}

static uint8_t TAS5805M_ReadRegRaw(uint8_t reg)
{
    return TAS5805M_ReadReg(reg);
}

static void TAS5805M_PrintAudioInterface(void)
{
    uint8_t sap1 = TAS5805M_ReadRegRaw(TAS_REG_SAP_CTRL_1);
    uint8_t sap2 = TAS5805M_ReadRegRaw(TAS_REG_SAP_CTRL_2);
    (void)sap1;
    (void)sap2;
}

void TAS5805M_DiagnosticStatus(const char *stage)
{
    uint8_t ctrl1 = TAS5805M_ReadReg(TAS_REG_DEVICE_CTRL_1);
    uint8_t ctrl2 = TAS5805M_ReadReg(TAS_REG_DEVICE_CTRL_2);
    uint8_t sap1 = TAS5805M_ReadReg(TAS_REG_SAP_CTRL_1);
    uint8_t sap2 = TAS5805M_ReadReg(TAS_REG_SAP_CTRL_2);
    uint8_t fs = TAS5805M_ReadReg(TAS_REG_FS_MON);
    uint8_t bck = TAS5805M_ReadReg(TAS_REG_BCK_MON);
    uint8_t clk = TAS5805M_ReadReg(TAS_REG_CLKDET_STATUS);
    uint8_t f0 = TAS5805M_ReadReg(TAS_REG_CHAN_FAULT);
    uint8_t f1 = TAS5805M_ReadReg(TAS_REG_GLOBAL_FAULT1);
    uint8_t f2 = TAS5805M_ReadReg(TAS_REG_GLOBAL_FAULT2);
    uint8_t fw = TAS5805M_ReadReg(TAS_REG_OT_WARNING);

    (void)ctrl1; (void)ctrl2; (void)sap1; (void)sap2;
    (void)fs; (void)bck; (void)clk; (void)f0; 
    (void)f1; (void)f2; (void)fw;

    TAS5805M_DecodeFaults();
}

static void TAS5805M_DecodeFaults(void)
{
    uint8_t f0 = TAS5805M_ReadReg(TAS_REG_CHAN_FAULT);
    uint8_t f1 = TAS5805M_ReadReg(TAS_REG_GLOBAL_FAULT1);
    uint8_t f2 = TAS5805M_ReadReg(TAS_REG_GLOBAL_FAULT2);
    uint8_t fw = TAS5805M_ReadReg(TAS_REG_OT_WARNING);

    if ((f0 == 0x00) && (f1 == 0x00) && (f2 == 0x00) && (fw == 0x00)) return;
}