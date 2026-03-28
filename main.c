/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <stdarg.h>

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
uint8_t ec200u_rx_byte;
uint8_t ec200u_rx_raw[256];
volatile uint16_t ec200u_rx_raw_index = 0;
char ec200u_rx_line[512];
volatile uint16_t ec200u_rx_index = 0;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define EC200U_TEST_COMMAND "ATI\r"
#define EC200U_TEST_TITLE   "Selected AT command"
#define EC200U_REPEAT_DELAY_MS 5000U

#ifndef HSEM_ID_0
#define HSEM_ID_0 (0U) /* HW semaphore 0*/
#endif

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart3;

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MPU_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART3_UART_Init(void);
static void MX_USART1_UART_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void Debug_Print(const char *msg)
{
    HAL_UART_Transmit(&huart3, (uint8_t *)msg, strlen(msg), 1000);
}

void Debug_Printf(const char *fmt, ...)
{
    char buf[256];
    va_list args;

    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    Debug_Print(buf);
}

HAL_StatusTypeDef EC200U_SetBaudRate(uint32_t baudrate)
{
    huart1.Init.BaudRate = baudrate;

    if (HAL_UART_DeInit(&huart1) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_UART_Init(&huart1) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_UARTEx_SetTxFifoThreshold(&huart1, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_UARTEx_SetRxFifoThreshold(&huart1, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
    {
        return HAL_ERROR;
    }

    if (HAL_UARTEx_DisableFifoMode(&huart1) != HAL_OK)
    {
        return HAL_ERROR;
    }

    return HAL_OK;
}

void EC200U_FlushRx(uint32_t quiet_time_ms)
{
    uint8_t dummy;
    uint32_t last_rx = HAL_GetTick();

    while ((HAL_GetTick() - last_rx) < quiet_time_ms)
    {
        if (HAL_UART_Receive(&huart1, &dummy, 1, 10) == HAL_OK)
        {
            last_rx = HAL_GetTick();
        }
    }
}

void EC200U_SendCmd(const char *cmd)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)cmd, strlen(cmd), 1000);

    Debug_Print("\r\n[STM32 -> EC200U] ");
    Debug_Print(cmd);
}

void EC200U_StartReceiveIT(void)
{
    /* IRQ path disabled for now; using polling in main loop */
}

void EC200U_ResetCapture(void)
{
    memset(ec200u_rx_raw, 0, sizeof(ec200u_rx_raw));
    ec200u_rx_raw_index = 0;
    memset(ec200u_rx_line, 0, sizeof(ec200u_rx_line));
    ec200u_rx_index = 0;
}

void EC200U_AppendVisibleChar(uint8_t byte)
{
    if (ec200u_rx_raw_index < sizeof(ec200u_rx_raw))
    {
        ec200u_rx_raw[ec200u_rx_raw_index++] = byte;
    }

    if (ec200u_rx_index >= (sizeof(ec200u_rx_line) - 6))
    {
        return;
    }

    if ((byte >= 32U) && (byte <= 126U))
    {
        ec200u_rx_line[ec200u_rx_index++] = (char)byte;
    }
    else if (byte == '\r')
    {
        memcpy(&ec200u_rx_line[ec200u_rx_index], "<CR>", 4);
        ec200u_rx_index += 4;
    }
    else if (byte == '\n')
    {
        memcpy(&ec200u_rx_line[ec200u_rx_index], "<LF>", 4);
        ec200u_rx_index += 4;
    }
    else
    {
        snprintf(&ec200u_rx_line[ec200u_rx_index], sizeof(ec200u_rx_line) - ec200u_rx_index, "<%02X>", byte);
        ec200u_rx_index += 4;
    }
}

uint8_t EC200U_ResponseLooksValid(const char *resp)
{
    if (strstr(resp, "OK") != NULL) return 1;
    if (strstr(resp, "ERROR") != NULL) return 1;
    if (strstr(resp, "RDY") != NULL) return 1;
    if (strstr(resp, "+CPIN") != NULL) return 1;
    if (strstr(resp, "Quectel") != NULL) return 1;

    return 0;
}

uint8_t EC200U_ResponseLooksPartial(const char *resp)
{
    if (strstr(resp, "AT") != NULL) return 1;
    if (strchr(resp, 'A') != NULL) return 1;
    if (strchr(resp, 'T') != NULL) return 1;

    return 0;
}

uint32_t EC200U_ReadAndPrint(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    uint32_t last_rx = start;
    uint32_t received = 0;

    EC200U_ResetCapture();

    while ((HAL_GetTick() - start) < timeout_ms)
    {
        if (HAL_UART_Receive(&huart1, &ec200u_rx_byte, 1, 10) == HAL_OK)
        {
            EC200U_AppendVisibleChar(ec200u_rx_byte);
            received++;
            last_rx = HAL_GetTick();
        }
        else if ((received > 0U) && ((HAL_GetTick() - last_rx) > 120U))
        {
            /* Cevap geldikten sonra hat bir sure sessiz kaldiysa cik */
            break;
        }
    }

    if (received == 0)
    {
        Debug_Print("\r\n[NO-RX]\r\n");
    }
    else
    {
        size_t i;

        Debug_Print("\r\n[HEX] ");
        for (i = 0; i < ec200u_rx_raw_index; i++)
        {
            char bstr[8];

            snprintf(bstr, sizeof(bstr), "%02X ", ec200u_rx_raw[i]);
            Debug_Print(bstr);
        }

        Debug_Print("\r\n");
    }

    return received;
}

uint8_t EC200U_ReadCompact(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    uint32_t last_rx = start;
    uint32_t received = 0;

    EC200U_ResetCapture();

    while ((HAL_GetTick() - start) < timeout_ms)
    {
        if (HAL_UART_Receive(&huart1, &ec200u_rx_byte, 1, 10) == HAL_OK)
        {
            EC200U_AppendVisibleChar(ec200u_rx_byte);
            received++;
            last_rx = HAL_GetTick();
        }
        else if ((received > 0U) && ((HAL_GetTick() - last_rx) > 120U))
        {
            break;
        }
    }

    if ((received > 0U) && EC200U_ResponseLooksValid(ec200u_rx_line))
    {
        Debug_Print("OK\r\n");
        return 1;
    }

    if (received == 0U)
    {
        Debug_Print("NO RESPONSE\r\n");
    }
    else
    {
        Debug_Print("UNEXPECTED: ");
        Debug_Print(ec200u_rx_line);
        Debug_Print("\r\n");
    }

    return 0;
}

void EC200U_PrintReadableResult(void)
{
    uint16_t i;

    for (i = 0; i < ec200u_rx_raw_index; i++)
    {
        uint8_t byte = ec200u_rx_raw[i];

        if (byte == '\r')
        {
            continue;
        }

        if (byte == '\n')
        {
            Debug_Print("\r\n");
            continue;
        }

        if ((byte >= 32U) && (byte <= 126U))
        {
            char ch[2];
            ch[0] = (char)byte;
            ch[1] = '\0';
            Debug_Print(ch);
        }
    }
}

uint8_t EC200U_SendAndDecode(const char *title, const char *cmd, uint32_t timeout_ms)
{
    uint32_t received;

    Debug_Print("\r\n========================================\r\n");
    Debug_Print(title);
    Debug_Print("\r\n");

    EC200U_FlushRx(100);
    EC200U_SendCmd(cmd);
    received = EC200U_ReadAndPrint(timeout_ms);

    if (received == 0U)
    {
        Debug_Print("Cevap yok.\r\n");
        return 0;
    }

    Debug_Print("\r\n[ASCII]:\r\n");
    EC200U_PrintReadableResult();
    Debug_Print("\r\n");
    return 1;
}

uint8_t EC200U_SendAndLog(const char *title, const char *cmd, uint32_t timeout_ms)
{
    uint32_t received;

    Debug_Print("\r\n----------------------------------------\r\n");
    Debug_Print(title);
    Debug_Print("\r\n");

    EC200U_FlushRx(100);
    EC200U_SendCmd(cmd);
    received = EC200U_ReadAndPrint(timeout_ms);

    if ((received > 0U) && EC200U_ResponseLooksValid(ec200u_rx_line))
    {
        Debug_Print("[PASS]\r\n");
        return 1;
    }

    Debug_Print("[FAIL]\r\n");
    return 0;
}

uint8_t EC200U_TryOneCommand(uint32_t baudrate, const char *cmd, uint32_t timeout_ms)
{
    uint32_t received;

    Debug_Printf("\r\n========== BAUD %lu ==========\r\n", baudrate);

    if (EC200U_SetBaudRate(baudrate) != HAL_OK)
    {
        Debug_Print("[UART REINIT ERROR]\r\n");
        return 0;
    }

    HAL_Delay(200);
    EC200U_FlushRx(100);
    EC200U_SendCmd(cmd);
    received = EC200U_ReadAndPrint(timeout_ms);

    if (received > 0)
    {
        if (EC200U_ResponseLooksValid(ec200u_rx_line))
        {
            Debug_Print("\r\n[VALID RESPONSE DETECTED]\r\n");
            return 2;
        }

        if (EC200U_ResponseLooksPartial(ec200u_rx_line))
        {
            Debug_Print("\r\n[PARTIAL RESPONSE DETECTED]\r\n");
            return 1;
        }

        Debug_Print("\r\n[RX DETECTED BUT NOT VALID]\r\n");
        return 1;
    }

    return 0;
}

void EC200U_AutoProbe(void)
{
    static const uint32_t baud_list[] = {
        115200, 9600, 57600, 38400, 19200, 230400, 460800, 921600
    };
    static const char *cmd_list[] = {
        "AT\r\n",
        "AT\r",
        "AT\n",
        "AT+CPIN?\r\n",
        "ATI\r\n",
        "ATE0\r\n"
    };
    size_t i;
    size_t j;
    uint8_t result;
    uint8_t partial_seen = 0;

    Debug_Print("\r\n===== EC200U AUTO PROBE START =====\r\n");
    Debug_Print("S901 sagda, DTR GND, D205 yanik olmalidir.\r\n");

    for (i = 0; i < (sizeof(baud_list) / sizeof(baud_list[0])); i++)
    {
        for (j = 0; j < (sizeof(cmd_list) / sizeof(cmd_list[0])); j++)
        {
            Debug_Printf("\r\n[TRY %lu/%lu] cmd=", (unsigned long)(i + 1), (unsigned long)(j + 1));
            Debug_Print(cmd_list[j]);

            result = EC200U_TryOneCommand(baud_list[i], cmd_list[j], 1500);

            if (result == 2U)
            {
                Debug_Printf("\r\n[SUCCESS] baud=%lu cmd=", baud_list[i]);
                Debug_Print(cmd_list[j]);
                Debug_Print("\r\n");
                return;
            }

            if (result == 1U)
            {
                partial_seen = 1;
            }

            HAL_Delay(300);
        }
    }

    Debug_Print("\r\n[AUTO PROBE FAILED]\r\n");
    if (partial_seen)
    {
        Debug_Print("Kismi veri alindi. Hat calisiyor ama cevap eksik/bozuk. UART pin mux, seviye ve temas kontrol edilmelidir.\r\n");
    }
    else
    {
        Debug_Print("UART pinleri / modül power / S901 / STM32 alternate function tekrar kontrol edilmelidir.\r\n");
    }
}

void EC200U_RunBasicTest(void)
{
    Debug_Print("\r\n===== EC200U NORMAL MODE =====\r\n");
    Debug_Print("Fixed UART: 115200 8N1, command terminator: CR\r\n");

    if (EC200U_SetBaudRate(115200) != HAL_OK)
    {
        Debug_Print("[UART INIT FAILED]\r\n");
        return;
    }

    HAL_Delay(300);

    if (!EC200U_SendAndLog("AT test", "AT\r", 1500))
    {
        Debug_Print("AT cevabi yok. Donanim veya modem durumu tekrar kontrol edilmeli.\r\n");
        return;
    }

    EC200U_SendAndLog("Disable echo", "ATE0\r", 1500);
    EC200U_SendAndLog("Module info", "ATI\r", 2000);
    EC200U_SendAndLog("SIM status", "AT+CPIN?\r", 2000);
    EC200U_SendAndLog("Signal quality", "AT+CSQ\r", 2000);
    EC200U_SendAndLog("Network registration", "AT+CREG?\r", 2000);
}

void EC200U_RunAtOnlyMode(void)
{
    Debug_Print("\r\n===== HEX + ASCII MODE =====\r\n");
    Debug_Print("Sadece EC200U_TEST_COMMAND satirini degistir.\r\n");

    if (EC200U_SetBaudRate(115200) != HAL_OK)
    {
        Debug_Print("UART INIT FAILED\r\n");
        return;
    }

    HAL_Delay(300);
    EC200U_FlushRx(100);

    while (1)
    {
        EC200U_SendAndDecode(EC200U_TEST_TITLE, EC200U_TEST_COMMAND, 2000);
        HAL_Delay(EC200U_REPEAT_DELAY_MS);
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        // byte'ı buffer'a koy
        if (ec200u_rx_index < sizeof(ec200u_rx_line) - 1)
        {
            ec200u_rx_line[ec200u_rx_index++] = ec200u_rx_byte;
            ec200u_rx_line[ec200u_rx_index] = '\0';
        }

        // her byte'ı debug terminale anında yaz
        HAL_UART_Transmit(&huart3, &ec200u_rx_byte, 1, 100);

        // tekrar receive başlat
        HAL_UART_Receive_IT(&huart1, &ec200u_rx_byte, 1);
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
/* USER CODE BEGIN Boot_Mode_Sequence_0 */
  int32_t timeout;
/* USER CODE END Boot_Mode_Sequence_0 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

/* USER CODE BEGIN Boot_Mode_Sequence_1 */
  /* Wait until CPU2 boots and enters in stop mode or timeout*/
  timeout = 0xFFFF;
  while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) != RESET) && (timeout-- > 0));
  if ( timeout < 0 )
  {
  Error_Handler();
  }
/* USER CODE END Boot_Mode_Sequence_1 */
  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();
/* USER CODE BEGIN Boot_Mode_Sequence_2 */
/* When system initialization is finished, Cortex-M7 will release Cortex-M4 by means of
HSEM notification */
/*HW semaphore Clock enable*/
__HAL_RCC_HSEM_CLK_ENABLE();
/*Take HSEM */
HAL_HSEM_FastTake(HSEM_ID_0);
/*Release HSEM in order to notify the CPU2(CM4)*/
HAL_HSEM_Release(HSEM_ID_0,0);
/* wait until CPU2 wakes up from stop mode */
timeout = 0xFFFF;
while((__HAL_RCC_GET_FLAG(RCC_FLAG_D2CKRDY) == RESET) && (timeout-- > 0));
if ( timeout < 0 )
{
Error_Handler();
}
/* USER CODE END Boot_Mode_Sequence_2 */

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART3_UART_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */


  Debug_Print("\r\n===== EC200U UART TEST START =====\r\n");

  EC200U_StartReceiveIT();

  /* Modem boot bekleme */
  HAL_Delay(10000);

  EC200U_RunAtOnlyMode();


  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    HAL_Delay(1000);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_DIRECT_SMPS_SUPPLY);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_DIV1;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 37;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_3;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 4096;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  huart1.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart1.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart1.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart1, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart1, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief USART3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART3_UART_Init(void)
{

  /* USER CODE BEGIN USART3_Init 0 */

  /* USER CODE END USART3_Init 0 */

  /* USER CODE BEGIN USART3_Init 1 */

  /* USER CODE END USART3_Init 1 */
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  huart3.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart3.Init.ClockPrescaler = UART_PRESCALER_DIV1;
  huart3.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetTxFifoThreshold(&huart3, UART_TXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_SetRxFifoThreshold(&huart3, UART_RXFIFO_THRESHOLD_1_8) != HAL_OK)
  {
    Error_Handler();
  }
  if (HAL_UARTEx_DisableFifoMode(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART3_Init 2 */

  /* USER CODE END USART3_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x0;
  MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
  MPU_InitStruct.SubRegionDisable = 0x87;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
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
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
