################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/app_main.c \
../Core/Src/bsp_audio.c \
../Core/Src/bsp_i2c.c \
../Core/Src/bsp_lcd.c \
../Core/Src/bsp_sdram.c \
../Core/Src/bsp_touch.c \
../Core/Src/freertos.c \
../Core/Src/lora_protocol.c \
../Core/Src/main.c \
../Core/Src/stm32f7xx_hal_msp.c \
../Core/Src/stm32f7xx_it.c \
../Core/Src/sx1278.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32f7xx.c \
../Core/Src/uart_console.c \
../Core/Src/ui_app.c \
../Core/Src/vocoder.c \
../Core/Src/voice_codec.c 

OBJS += \
./Core/Src/app_main.o \
./Core/Src/bsp_audio.o \
./Core/Src/bsp_i2c.o \
./Core/Src/bsp_lcd.o \
./Core/Src/bsp_sdram.o \
./Core/Src/bsp_touch.o \
./Core/Src/freertos.o \
./Core/Src/lora_protocol.o \
./Core/Src/main.o \
./Core/Src/stm32f7xx_hal_msp.o \
./Core/Src/stm32f7xx_it.o \
./Core/Src/sx1278.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32f7xx.o \
./Core/Src/uart_console.o \
./Core/Src/ui_app.o \
./Core/Src/vocoder.o \
./Core/Src/voice_codec.o 

C_DEPS += \
./Core/Src/app_main.d \
./Core/Src/bsp_audio.d \
./Core/Src/bsp_i2c.d \
./Core/Src/bsp_lcd.d \
./Core/Src/bsp_sdram.d \
./Core/Src/bsp_touch.d \
./Core/Src/freertos.d \
./Core/Src/lora_protocol.d \
./Core/Src/main.d \
./Core/Src/stm32f7xx_hal_msp.d \
./Core/Src/stm32f7xx_it.d \
./Core/Src/sx1278.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32f7xx.d \
./Core/Src/uart_console.d \
./Core/Src/ui_app.d \
./Core/Src/vocoder.d \
./Core/Src/voice_codec.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m7 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F746xx -DCODEC2_MODE_EN_DEFAULT=0 -DCODEC2_MODE_2400_EN=1 -D__EMBEDDED__ -c -I../Core/Inc -I../FATFS/Target -I../FATFS/App -I../USB_HOST/App -I../USB_HOST/Target -I../Drivers/STM32F7xx_HAL_Driver/Inc -I../Drivers/STM32F7xx_HAL_Driver/Inc/Legacy -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM7/r0p1 -I../Middlewares/Third_Party/FatFs/src -I../Middlewares/ST/STM32_USB_Host_Library/Core/Inc -I../Middlewares/ST/STM32_USB_Host_Library/Class/CDC/Inc -I../Drivers/CMSIS/Device/ST/STM32F7xx/Include -I../Drivers/CMSIS/Include -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv5-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/app_main.cyclo ./Core/Src/app_main.d ./Core/Src/app_main.o ./Core/Src/app_main.su ./Core/Src/bsp_audio.cyclo ./Core/Src/bsp_audio.d ./Core/Src/bsp_audio.o ./Core/Src/bsp_audio.su ./Core/Src/bsp_i2c.cyclo ./Core/Src/bsp_i2c.d ./Core/Src/bsp_i2c.o ./Core/Src/bsp_i2c.su ./Core/Src/bsp_lcd.cyclo ./Core/Src/bsp_lcd.d ./Core/Src/bsp_lcd.o ./Core/Src/bsp_lcd.su ./Core/Src/bsp_sdram.cyclo ./Core/Src/bsp_sdram.d ./Core/Src/bsp_sdram.o ./Core/Src/bsp_sdram.su ./Core/Src/bsp_touch.cyclo ./Core/Src/bsp_touch.d ./Core/Src/bsp_touch.o ./Core/Src/bsp_touch.su ./Core/Src/freertos.cyclo ./Core/Src/freertos.d ./Core/Src/freertos.o ./Core/Src/freertos.su ./Core/Src/lora_protocol.cyclo ./Core/Src/lora_protocol.d ./Core/Src/lora_protocol.o ./Core/Src/lora_protocol.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/stm32f7xx_hal_msp.cyclo ./Core/Src/stm32f7xx_hal_msp.d ./Core/Src/stm32f7xx_hal_msp.o ./Core/Src/stm32f7xx_hal_msp.su ./Core/Src/stm32f7xx_it.cyclo ./Core/Src/stm32f7xx_it.d ./Core/Src/stm32f7xx_it.o ./Core/Src/stm32f7xx_it.su ./Core/Src/sx1278.cyclo ./Core/Src/sx1278.d ./Core/Src/sx1278.o ./Core/Src/sx1278.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32f7xx.cyclo ./Core/Src/system_stm32f7xx.d ./Core/Src/system_stm32f7xx.o ./Core/Src/system_stm32f7xx.su ./Core/Src/uart_console.cyclo ./Core/Src/uart_console.d ./Core/Src/uart_console.o ./Core/Src/uart_console.su ./Core/Src/ui_app.cyclo ./Core/Src/ui_app.d ./Core/Src/ui_app.o ./Core/Src/ui_app.su ./Core/Src/vocoder.cyclo ./Core/Src/vocoder.d ./Core/Src/vocoder.o ./Core/Src/vocoder.su ./Core/Src/voice_codec.cyclo ./Core/Src/voice_codec.d ./Core/Src/voice_codec.o ./Core/Src/voice_codec.su

.PHONY: clean-Core-2f-Src

