################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/codec2/codebook.c \
../Core/Src/codec2/codebookge.c \
../Core/Src/codec2/codec2.c \
../Core/Src/codec2/codec2_fft.c \
../Core/Src/codec2/dump.c \
../Core/Src/codec2/filter.c \
../Core/Src/codec2/interp.c \
../Core/Src/codec2/kiss_fft.c \
../Core/Src/codec2/kiss_fftr.c \
../Core/Src/codec2/lpc.c \
../Core/Src/codec2/lsp.c \
../Core/Src/codec2/mbest.c \
../Core/Src/codec2/nlp.c \
../Core/Src/codec2/pack.c \
../Core/Src/codec2/phase.c \
../Core/Src/codec2/postfilter.c \
../Core/Src/codec2/quantise.c \
../Core/Src/codec2/sine.c 

OBJS += \
./Core/Src/codec2/codebook.o \
./Core/Src/codec2/codebookge.o \
./Core/Src/codec2/codec2.o \
./Core/Src/codec2/codec2_fft.o \
./Core/Src/codec2/dump.o \
./Core/Src/codec2/filter.o \
./Core/Src/codec2/interp.o \
./Core/Src/codec2/kiss_fft.o \
./Core/Src/codec2/kiss_fftr.o \
./Core/Src/codec2/lpc.o \
./Core/Src/codec2/lsp.o \
./Core/Src/codec2/mbest.o \
./Core/Src/codec2/nlp.o \
./Core/Src/codec2/pack.o \
./Core/Src/codec2/phase.o \
./Core/Src/codec2/postfilter.o \
./Core/Src/codec2/quantise.o \
./Core/Src/codec2/sine.o 

C_DEPS += \
./Core/Src/codec2/codebook.d \
./Core/Src/codec2/codebookge.d \
./Core/Src/codec2/codec2.d \
./Core/Src/codec2/codec2_fft.d \
./Core/Src/codec2/dump.d \
./Core/Src/codec2/filter.d \
./Core/Src/codec2/interp.d \
./Core/Src/codec2/kiss_fft.d \
./Core/Src/codec2/kiss_fftr.d \
./Core/Src/codec2/lpc.d \
./Core/Src/codec2/lsp.d \
./Core/Src/codec2/mbest.d \
./Core/Src/codec2/nlp.d \
./Core/Src/codec2/pack.d \
./Core/Src/codec2/phase.d \
./Core/Src/codec2/postfilter.d \
./Core/Src/codec2/quantise.d \
./Core/Src/codec2/sine.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/codec2/%.o Core/Src/codec2/%.su Core/Src/codec2/%.cyclo: ../Core/Src/codec2/%.c Core/Src/codec2/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m7 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F746xx -DCODEC2_MODE_EN_DEFAULT=0 -DCODEC2_MODE_2400_EN=1 -D__EMBEDDED__ -c -I../Core/Inc -I../FATFS/Target -I../FATFS/App -I../USB_HOST/App -I../USB_HOST/Target -I../Drivers/STM32F7xx_HAL_Driver/Inc -I../Drivers/STM32F7xx_HAL_Driver/Inc/Legacy -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM7/r0p1 -I../Middlewares/Third_Party/FatFs/src -I../Middlewares/ST/STM32_USB_Host_Library/Core/Inc -I../Middlewares/ST/STM32_USB_Host_Library/Class/CDC/Inc -I../Drivers/CMSIS/Device/ST/STM32F7xx/Include -I../Drivers/CMSIS/Include -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv5-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Core-2f-Src-2f-codec2

clean-Core-2f-Src-2f-codec2:
	-$(RM) ./Core/Src/codec2/codebook.cyclo ./Core/Src/codec2/codebook.d ./Core/Src/codec2/codebook.o ./Core/Src/codec2/codebook.su ./Core/Src/codec2/codebookge.cyclo ./Core/Src/codec2/codebookge.d ./Core/Src/codec2/codebookge.o ./Core/Src/codec2/codebookge.su ./Core/Src/codec2/codec2.cyclo ./Core/Src/codec2/codec2.d ./Core/Src/codec2/codec2.o ./Core/Src/codec2/codec2.su ./Core/Src/codec2/codec2_fft.cyclo ./Core/Src/codec2/codec2_fft.d ./Core/Src/codec2/codec2_fft.o ./Core/Src/codec2/codec2_fft.su ./Core/Src/codec2/dump.cyclo ./Core/Src/codec2/dump.d ./Core/Src/codec2/dump.o ./Core/Src/codec2/dump.su ./Core/Src/codec2/filter.cyclo ./Core/Src/codec2/filter.d ./Core/Src/codec2/filter.o ./Core/Src/codec2/filter.su ./Core/Src/codec2/interp.cyclo ./Core/Src/codec2/interp.d ./Core/Src/codec2/interp.o ./Core/Src/codec2/interp.su ./Core/Src/codec2/kiss_fft.cyclo ./Core/Src/codec2/kiss_fft.d ./Core/Src/codec2/kiss_fft.o ./Core/Src/codec2/kiss_fft.su ./Core/Src/codec2/kiss_fftr.cyclo ./Core/Src/codec2/kiss_fftr.d ./Core/Src/codec2/kiss_fftr.o ./Core/Src/codec2/kiss_fftr.su ./Core/Src/codec2/lpc.cyclo ./Core/Src/codec2/lpc.d ./Core/Src/codec2/lpc.o ./Core/Src/codec2/lpc.su ./Core/Src/codec2/lsp.cyclo ./Core/Src/codec2/lsp.d ./Core/Src/codec2/lsp.o ./Core/Src/codec2/lsp.su ./Core/Src/codec2/mbest.cyclo ./Core/Src/codec2/mbest.d ./Core/Src/codec2/mbest.o ./Core/Src/codec2/mbest.su ./Core/Src/codec2/nlp.cyclo ./Core/Src/codec2/nlp.d ./Core/Src/codec2/nlp.o ./Core/Src/codec2/nlp.su ./Core/Src/codec2/pack.cyclo ./Core/Src/codec2/pack.d ./Core/Src/codec2/pack.o ./Core/Src/codec2/pack.su ./Core/Src/codec2/phase.cyclo ./Core/Src/codec2/phase.d ./Core/Src/codec2/phase.o ./Core/Src/codec2/phase.su ./Core/Src/codec2/postfilter.cyclo ./Core/Src/codec2/postfilter.d ./Core/Src/codec2/postfilter.o ./Core/Src/codec2/postfilter.su ./Core/Src/codec2/quantise.cyclo ./Core/Src/codec2/quantise.d ./Core/Src/codec2/quantise.o ./Core/Src/codec2/quantise.su ./Core/Src/codec2/sine.cyclo ./Core/Src/codec2/sine.d ./Core/Src/codec2/sine.o ./Core/Src/codec2/sine.su

.PHONY: clean-Core-2f-Src-2f-codec2

