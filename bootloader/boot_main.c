/*
 * stm32-fota bootloader - the parts of a CubeMX main.c that change.
 *
 * Create a separate CubeMX project for the bootloader (same MCU) and enable
 * only what the bootloader touches:
 *   - nothing else if both slots are in internal flash
 *   - the SPI and CS pin of the external flash if a slot uses W25Q
 *   - optionally a UART for FOTA_LOG output
 * Then:
 *   - add the fota/ folder to the build and the folder that holds the
 *     shared fota_config.h to the include path
 *   - add FOTA_BOOTLOADER to the preprocessor symbols (-DFOTA_BOOTLOADER);
 *     the updater, HTTP client and modem drivers then compile to nothing
 *   - set FLASH in the linker script to FOTA_BOOT_ADDR / FOTA_BOOT_SIZE
 *   - build with -Os and check the size with arm-none-eabi-size
 * Step by step: docs/porting.md.
 */
#include "main.h"

/* USER CODE BEGIN Includes */
#include "fota.h"
/* USER CODE END Includes */

int main(void)
{
    HAL_Init();

    /* The reset clock (HSI) is enough for flash work. Keep the generated
     * SystemClock_Config() call if you want faster SPI or CRC checks. */

    MX_GPIO_Init();
    MX_SPI1_Init();                     /* only if a slot is on W25Q */

    /* USER CODE BEGIN 2 */
    fota_boot();                        /* installs or rolls back if needed, then jumps */
    /* USER CODE END 2 */

    while (1) {
    }
}

/* USER CODE BEGIN 4 */
/* Called when no runnable application is left. Blink an LED so the board
 * does not look dead. Without this function a weak one just loops. */
void fota_boot_failed(void)
{
    for (;;) {
        /* HAL_GPIO_TogglePin(LED_GPIO_Port, LED_Pin); */
        HAL_Delay(150);
    }
}
/* USER CODE END 4 */
