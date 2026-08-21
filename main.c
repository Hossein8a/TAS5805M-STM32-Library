/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Simple WAV Audio Player (SD Card + I2S + TAS5805M)
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "fatfs.h"
#include "tas5805m.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h> 
#include <stdbool.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define CHUNK_SIZE 2048
#define I2S_BUFFER_SAMPLES (CHUNK_SIZE * 4)
#define SINE_FREQ_HZ 440.0f
#define SAMPLE_RATE 48000.0f
#define AMPLITUDE 8000.0f // ????? ????? ??? (?????? 32767)
#define PI 3.14159265358979f

/* Audio uses the proven 8-bit mono -> 16-bit stereo path. */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;
I2S_HandleTypeDef hi2s2;
SPI_HandleTypeDef hspi1;
DMA_HandleTypeDef hdma_spi2_tx;
DMA_HandleTypeDef hdma_tim3_ch4_up;
TIM_HandleTypeDef htim3;
/* USER CODE BEGIN PV */
FATFS fs;
FIL fil;
FRESULT fres;

// Audio Variables
uint8_t read_buffer[CHUNK_SIZE];
int16_t i2s_buffer[I2S_BUFFER_SAMPLES];
volatile uint8_t buffer_half_empty = 0;
volatile uint8_t audio_playing = 0;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_SPI1_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2S2_Init(void);

/* USER CODE BEGIN PFP */
void Convert_8b_Mono_to_16b_Stereo(uint8_t *in_buf, int16_t *out_buf, uint16_t num_samples);
void StartI2S(void);
void Start_WAV(const char* filename);
void Stop_WAV(void);
void Update_Audio(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
int _write(int file, char *ptr, int len)
{
  for (int i = 0; i < len; i++)
  {
    ITM_SendChar((*ptr++));
  }
  return len;
}
void Generate_Sine_Wave(int16_t *buffer, uint16_t num_samples) {
    static float phase = 0.0f;
    float phase_inc = (2.0f * 3.14159265f * 440.0f) / 48000.0f;
    
    for (uint16_t i = 0; i < num_samples; i += 2) {
        int16_t val = (int16_t)(sinf(phase) * 8000.0f); // 8000 = Amplitude
        buffer[i] = val;       // Left
        buffer[i+1] = val;     // Right
        phase += phase_inc;
        if (phase >= (2.0f * 3.14159265f)) phase -= (2.0f * 3.14159265f);
    }
}
void Start_Sine(void)
{
    // ?. ?? ???? ?? ???? ?? ????? ?? ??? ??????
    Generate_Sine_Wave(&i2s_buffer[0], I2S_BUFFER_SAMPLES);

    buffer_half_empty = 0;
    audio_playing = 1;

    // ?. ?????? ???? ?????? DMA
    StartI2S();

    // ?. ???? ???? ? ?????? TAS5805M (?????? ????? Start_WAV)
    TAS5805M_SetState(TAS5805M_STATE_HIZ);
    HAL_Delay(20);
    TAS5805M_ClearFaults();
    HAL_Delay(20);
    TAS5805M_InitDSP();
    TAS5805M_SetState(TAS5805M_STATE_PLAY);
    HAL_Delay(100);
}

void Update_Sine(void)
{
    if (!audio_playing)
        return;

    // ??? ???? ??? ???? ????? ???? ?? ?? ?? ????? ???? ?????? ?? ??
    if (buffer_half_empty == 1)
    {
        Generate_Sine_Wave(&i2s_buffer[0], I2S_BUFFER_SAMPLES / 2);
        buffer_half_empty = 0;
    }
    // ??? ???? ??? ???? ????? ???? ?? ?? ?? ??
    else if (buffer_half_empty == 2)
    {
        Generate_Sine_Wave(&i2s_buffer[I2S_BUFFER_SAMPLES / 2], I2S_BUFFER_SAMPLES / 2);
        buffer_half_empty = 0;
    }
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/
  HAL_Init();
  SystemClock_Config();

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_SPI1_Init();
  MX_FATFS_Init();
  MX_I2C1_Init();
  MX_I2S2_Init();
  
  /* USER CODE BEGIN 2 */
  HAL_Delay(500);

  // 1. SD Card Initialization
  fres = f_mount(&fs, "", 1);

  // 2. TAS5805M + Audio Hardware Init
  TAS5805M_Init(&hi2c1, true, 85, true);
  TAS5805M_HardwareReset(PDN_TAS_GPIO_Port, PDN_TAS_Pin);
  HAL_Delay(20);

  // 3. Start Audio Playback (Looping 1.wav)
  Start_WAV("music.wav");
  //Start_Sine();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
      // Audio engine: continually refills the I2S DMA buffers from the SD card
      Update_Audio();
     // Update_Sine();      
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration (36MHz Sys + Valid I2S Clock)
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 72;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4; // 36 MHz Setup
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) { Error_Handler(); }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1; 
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK) { Error_Handler(); }

  // I2S Clock Setup
  PeriphClkInitStruct.PeriphClockSelection = RCC_PERIPHCLK_I2S;
  PeriphClkInitStruct.PLLI2S.PLLI2SN = 192;
  PeriphClkInitStruct.PLLI2S.PLLI2SR = 5;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInitStruct) != HAL_OK) { Error_Handler(); }
}

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK) { Error_Handler(); }
}

static void MX_I2S2_Init(void)
{
  hi2s2.Instance = SPI2;
  hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
  hi2s2.Init.Standard = I2S_STANDARD_PHILIPS;
  hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B;
  hi2s2.Init.MCLKOutput = I2S_MCLKOUTPUT_DISABLE;
  hi2s2.Init.AudioFreq = I2S_AUDIOFREQ_48K;
  hi2s2.Init.CPOL = I2S_CPOL_LOW;
  hi2s2.Init.ClockSource = I2S_CLOCK_PLL;
  hi2s2.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;
  if (HAL_I2S_Init(&hi2s2) != HAL_OK) { Error_Handler(); }
}

static void MX_SPI1_Init(void)
{
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_2;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK) { Error_Handler(); }
}

static void MX_DMA_Init(void)
{
  __HAL_RCC_DMA1_CLK_ENABLE();
  HAL_NVIC_SetPriority(DMA1_Stream4_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Stream4_IRQn);
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* SD card CS must be HIGH when idle, as in the working audio code. */
  HAL_GPIO_WritePin(GPIOA, CS_SdCard_Pin, GPIO_PIN_SET);
  
  /* Do not force ADR_TAS low. TAS5805M address is selected by the hardware ADR resistor. */
  HAL_GPIO_WritePin(GPIOC, PDN_TAS_Pin, GPIO_PIN_RESET);

  GPIO_InitStruct.Pin = CS_SdCard_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = PDN_TAS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = CD_SdCard_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(CD_SdCard_GPIO_Port, &GPIO_InitStruct);
}

/* USER CODE BEGIN 4 */

// ============================================================================
// Audio playback: proven SD -> 8-bit mono -> 16-bit stereo -> I2S DMA
// ============================================================================
void Convert_8b_Mono_to_16b_Stereo(uint8_t* in_buf, int16_t* out_buf, uint16_t num_samples)
{
    for (uint16_t i = 0; i < num_samples; i++)
    {
        int16_t sample16 = ((int16_t)in_buf[i] - 128) << 8;
        out_buf[i * 2]     = sample16;
        out_buf[i * 2 + 1] = sample16;
    }
}

void Stop_WAV(void)
{
    if (!audio_playing)
        return;

    TAS5805M_SetState(TAS5805M_STATE_HIZ);
    HAL_I2S_DMAStop(&hi2s2);
    f_close(&fil);
    audio_playing = 0;
    buffer_half_empty = 0;
}

void StartI2S(void)
{
    HAL_I2S_DMAStop(&hi2s2);

    if (HAL_I2S_Transmit_DMA(&hi2s2,
                             (uint16_t*)i2s_buffer,
                             I2S_BUFFER_SAMPLES) != HAL_OK)
    {
        Error_Handler();
    }
}

void Start_WAV(const char* filename)
{
    if (audio_playing)
        Stop_WAV();

    if (f_open(&fil, filename, FA_READ) != FR_OK)
    {
        return;
    }

    /* WAV header = 44 bytes for the supported PCM files. */
    if (f_lseek(&fil, 44) != FR_OK)
    {
        f_close(&fil);
        return;
    }

    UINT n1 = 0;
    UINT n2 = 0;

    if (f_read(&fil, read_buffer, CHUNK_SIZE, &n1) != FR_OK || n1 == 0)
    {
        f_close(&fil);
        return;
    }
    Convert_8b_Mono_to_16b_Stereo(read_buffer, &i2s_buffer[0], n1);

    if (f_read(&fil, read_buffer, CHUNK_SIZE, &n2) != FR_OK)
    {
        n2 = 0;
    }

    if (n2 > 0)
        Convert_8b_Mono_to_16b_Stereo(read_buffer,
                                      &i2s_buffer[CHUNK_SIZE * 2],
                                      n2);

    /* Fill any incomplete second half with silence. */
    if (n2 < CHUNK_SIZE)
    {
        memset(&i2s_buffer[CHUNK_SIZE * 2 + (n2 * 2)],
               0,
               (CHUNK_SIZE - n2) * 2 * sizeof(int16_t));
    }

    buffer_half_empty = 0;
    audio_playing = 1;

    StartI2S();

    /* Same proven TAS5805M startup sequence used by the working audio code. */
    TAS5805M_SetState(TAS5805M_STATE_HIZ);
    HAL_Delay(20);
    TAS5805M_ClearFaults();
    HAL_Delay(20);
    TAS5805M_InitDSP();
    TAS5805M_SetState(TAS5805M_STATE_PLAY);
    HAL_Delay(100);
}

void Update_Audio(void)
{
    if (!audio_playing)
        return;

    UINT n = 0;

    if (buffer_half_empty == 1)
    {
        /* Refill first half. Loop the selected WAV when it reaches EOF. */
        if (f_read(&fil, read_buffer, CHUNK_SIZE, &n) != FR_OK)
            n = 0;

        if (n < CHUNK_SIZE)
        {
            if (f_lseek(&fil, 44) == FR_OK)
            {
                UINT extra = 0;
                if (f_read(&fil, read_buffer + n, CHUNK_SIZE - n, &extra) == FR_OK)
                    n += extra;
            }
        }

        if (n > 0)
            Convert_8b_Mono_to_16b_Stereo(read_buffer,
                                          &i2s_buffer[0],
                                          n);

        if (n < CHUNK_SIZE)
        {
            memset(&i2s_buffer[n * 2],
                   0,
                   (CHUNK_SIZE - n) * 2 * sizeof(int16_t));
        }

        buffer_half_empty = 0;
    }
    else if (buffer_half_empty == 2)
    {
        /* Refill second half. Loop the selected WAV when it reaches EOF. */
        if (f_read(&fil, read_buffer, CHUNK_SIZE, &n) != FR_OK)
            n = 0;

        if (n < CHUNK_SIZE)
        {
            if (f_lseek(&fil, 44) == FR_OK)
            {
                UINT extra = 0;
                if (f_read(&fil, read_buffer + n, CHUNK_SIZE - n, &extra) == FR_OK)
                    n += extra;
            }
        }

        if (n > 0)
            Convert_8b_Mono_to_16b_Stereo(read_buffer,
                                          &i2s_buffer[CHUNK_SIZE * 2],
                                          n);

        if (n < CHUNK_SIZE)
        {
            memset(&i2s_buffer[CHUNK_SIZE * 2 + n * 2],
                   0,
                   (CHUNK_SIZE - n) * 2 * sizeof(int16_t));
        }

        buffer_half_empty = 0;
    }
}

void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance == SPI2)
        buffer_half_empty = 1;
}

void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *hi2s)
{
    if (hi2s->Instance == SPI2)
        buffer_half_empty = 2;
}

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */