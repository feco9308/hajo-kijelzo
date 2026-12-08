cmake_minimum_required(VERSION 3.22)
set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_LIST_DIR}/cmake/arm-none-eabi.cmake" CACHE FILEPATH "")
project(sharp_lcd C ASM)
option(VEGA_CAN "Build relocated CAN application and bootloader" OFF)
set(VEGA_APP_VERSION "0x00010002" CACHE STRING "Application numeric version (uint32)")
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Confirmed by user: STM32G431CBU6, 128 KiB flash, UFQFPN48.
set(HAL Drivers/STM32G4xx_HAL_Driver)
set(DEVICE Drivers/CMSIS/Device/ST/STM32G4xx)
set(USBD Drivers/STM32_USB_Device_Library)
add_executable(sharp_lcd
    Core/Src/main.c Core/Src/sharp_ls044q7dh01.c Core/Src/debug_control.c Core/Src/boat_demo.c
    ${DEVICE}/Source/Templates/system_stm32g4xx.c
    ${DEVICE}/Source/Templates/gcc/startup_stm32g431xx.s)
if(NOT VEGA_CAN)
target_sources(sharp_lcd PRIVATE USB/Src/usbd_conf.c USB/Src/usbd_desc.c
    USB/Src/usb_diag.c USB/Src/usb_manual.c
    ${USBD}/Core/Src/usbd_core.c ${USBD}/Core/Src/usbd_ctlreq.c ${USBD}/Core/Src/usbd_ioreq.c
    ${USBD}/Class/CDC/Src/usbd_cdc.c ${HAL}/Src/stm32g4xx_ll_usb.c
    ${HAL}/Src/stm32g4xx_hal_pcd.c ${HAL}/Src/stm32g4xx_hal_pcd_ex.c)
else()
    target_sources(sharp_lcd PRIVATE common/usb_disabled.c)
endif()
foreach(module hal hal_cortex hal_dma hal_flash hal_flash_ex hal_gpio hal_pwr hal_pwr_ex hal_rcc hal_rcc_ex hal_spi hal_tim hal_tim_ex)
    target_sources(sharp_lcd PRIVATE ${HAL}/Src/stm32g4xx_${module}.c)
endforeach()
target_include_directories(sharp_lcd PRIVATE Core/Inc ${HAL}/Inc ${DEVICE}/Include Drivers/CMSIS_5/CMSIS/Core/Include)
target_include_directories(sharp_lcd PRIVATE USB/Inc ${USBD}/Core/Inc ${USBD}/Class/CDC/Inc)
target_compile_definitions(sharp_lcd PRIVATE STM32G431xx USE_HAL_DRIVER)
target_compile_options(sharp_lcd PRIVATE -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -Og -g3 -ffunction-sections -fdata-sections -Wall -Wextra -Werror)
target_link_options(sharp_lcd PRIVATE -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -nostartfiles
    -T${CMAKE_CURRENT_SOURCE_DIR}/STM32G431CBU6_FLASH.ld --specs=nano.specs --specs=nosys.specs
    -Wl,--gc-sections,-Map=${CMAKE_CURRENT_BINARY_DIR}/sharp_lcd.map -Wl,--print-memory-usage)
set_target_properties(sharp_lcd PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/STM32G431CBU6_FLASH.ld)

if(VEGA_CAN)
    set(COMMON common/vega_can.c common/vega_integrity.c common/vega_retained.c
        ThirdParty/tinycrypt/src/sha256.c ThirdParty/tinycrypt/src/hmac.c ThirdParty/tinycrypt/src/utils.c)
    set(CAN_HAL ${HAL}/Src/stm32g4xx_hal_fdcan.c ${HAL}/Src/stm32g4xx_hal_rng.c)
    add_executable(vega_bootloader bootloader/main.c bootloader/flash.c ${COMMON} ${CAN_HAL}
        ${DEVICE}/Source/Templates/system_stm32g4xx.c ${DEVICE}/Source/Templates/gcc/startup_stm32g431xx.s)
    add_executable(vega_can_probe bootloader/can_probe.c ${COMMON} ${CAN_HAL}
        ${DEVICE}/Source/Templates/system_stm32g4xx.c ${DEVICE}/Source/Templates/gcc/startup_stm32g431xx.s)
    foreach(module hal hal_cortex hal_dma hal_flash hal_flash_ex hal_gpio hal_pwr hal_pwr_ex hal_rcc hal_rcc_ex hal_iwdg)
        target_sources(vega_bootloader PRIVATE ${HAL}/Src/stm32g4xx_${module}.c)
        target_sources(vega_can_probe PRIVATE ${HAL}/Src/stm32g4xx_${module}.c)
    endforeach()
    target_sources(sharp_lcd PRIVATE common/vega_info.c common/nmea2000.c Core/Src/nmea_display.c ${COMMON} ${CAN_HAL})
    target_compile_definitions(sharp_lcd PRIVATE VEGA_VERSION=${VEGA_APP_VERSION}U VEGA_CAN_APPLICATION USER_VECT_TAB_ADDRESS VECT_TAB_OFFSET=0x8000U)
    # Replace the legacy linker option only for the explicitly selected CAN build.
    get_target_property(APP_LINK sharp_lcd LINK_OPTIONS)
    list(REMOVE_ITEM APP_LINK "-T${CMAKE_CURRENT_SOURCE_DIR}/STM32G431CBU6_FLASH.ld")
    set_property(TARGET sharp_lcd PROPERTY LINK_OPTIONS ${APP_LINK} "-T${CMAKE_CURRENT_SOURCE_DIR}/bootloader/application.ld")
    set_property(TARGET sharp_lcd PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/bootloader/application.ld)
    foreach(target sharp_lcd vega_bootloader)
        target_include_directories(${target} PRIVATE common ThirdParty/tinycrypt/include)
    endforeach()
    target_include_directories(vega_bootloader PRIVATE Core/Inc ${HAL}/Inc ${DEVICE}/Include Drivers/CMSIS_5/CMSIS/Core/Include)
    target_compile_definitions(vega_bootloader PRIVATE STM32G431xx USE_HAL_DRIVER VEGA_BOOTLOADER)
    target_compile_definitions(vega_can_probe PRIVATE STM32G431xx USE_HAL_DRIVER VEGA_CAN_DIAGNOSTIC)
    get_target_property(PROBE_INC vega_bootloader INCLUDE_DIRECTORIES)
    target_include_directories(vega_can_probe PRIVATE ${PROBE_INC})
    target_compile_options(vega_bootloader PRIVATE -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -Os -g3 -ffunction-sections -fdata-sections -Wall -Wextra -Werror)
    target_link_options(vega_bootloader PRIVATE -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -nostartfiles
        -T${CMAKE_CURRENT_SOURCE_DIR}/bootloader/bootloader.ld --specs=nano.specs --specs=nosys.specs
        -Wl,--gc-sections,-Map=${CMAKE_CURRENT_BINARY_DIR}/vega_bootloader.map -Wl,--print-memory-usage)
    set_target_properties(vega_bootloader PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/bootloader/bootloader.ld)
    get_target_property(PROBE_CC vega_bootloader COMPILE_OPTIONS)
    target_compile_options(vega_can_probe PRIVATE ${PROBE_CC} -Wno-unused-function)
    target_link_options(vega_can_probe PRIVATE -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -nostartfiles
        -T${CMAKE_CURRENT_SOURCE_DIR}/bootloader/probe.ld --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections)
    set_target_properties(vega_can_probe PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/bootloader/probe.ld)
    add_custom_command(TARGET vega_bootloader POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:vega_bootloader> ${CMAKE_CURRENT_BINARY_DIR}/vega_bootloader.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:vega_bootloader>)
endif()
target_link_libraries(sharp_lcd PRIVATE m)
add_custom_command(TARGET sharp_lcd POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:sharp_lcd> ${CMAKE_CURRENT_BINARY_DIR}/sharp_lcd.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:sharp_lcd> ${CMAKE_CURRENT_BINARY_DIR}/sharp_lcd.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:sharp_lcd>)
