# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(tracegale_cred_modem_test)

# src/modem/modem_key_mgmt.h and src/nrf_modem_at.h are the test's own stand-ins for the SDK's headers, declaring only what
# the backend calls. Upstream Zephyr has no modem library, so Kconfig can't set these; the backend is built as with enrollment.
target_compile_definitions(app PRIVATE CONFIG_TRACEGALE_CRED_NRF_MODEM=1 CONFIG_TRACEGALE_ENROLL=1
  CONFIG_TRACEGALE_CLAIM_SEC_TAG=1414987777)
target_include_directories(app PRIVATE src ${ZEPHYR_TRACEGALE_MODULE_DIR}/firmware/src)
target_sources(app PRIVATE
  src/main.c
  ${ZEPHYR_TRACEGALE_MODULE_DIR}/firmware/src/cred_nrf_modem.c
  ${ZEPHYR_TRACEGALE_MODULE_DIR}/firmware/src/sha256.c)
