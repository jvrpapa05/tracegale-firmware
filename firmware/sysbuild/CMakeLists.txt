# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0

if(SB_CONFIG_TRACEGALE_APP_ENABLED)
  if(NOT SB_CONFIG_BOOTLOADER_MCUBOOT)
    message(WARNING
      "Tracegale: OTA updates are off for this build, because MCUboot isn't enabled.\n"
      "Possible reasons: the board has no boot_partition, the board is listed in "
      "${CMAKE_CURRENT_LIST_DIR}/mcuboot-unsupported-boards.txt, the workspace doesn't include the "
      "mcuboot module, or sysbuild.conf turned it off.")
  elseif(SB_CONFIG_BOOT_SIGNATURE_KEY_FILE MATCHES "^${ZEPHYR_MCUBOOT_MODULE_DIR}/")
    message(WARNING
      "Tracegale: OTA updates are off, because this build's MCUboot has its public development key: "
      "${SB_CONFIG_BOOT_SIGNATURE_KEY_FILE}\n"
      "Anyone can sign firmware with that key, and Tracegale's server refuses images signed with it. Create a private "
      "key, keep it offline, and set SB_CONFIG_BOOT_SIGNATURE_KEY_FILE in sysbuild.conf; updates then turn on. NEVER "
      "ship a device with the development key: whatever else updates it would run anything signed with it.")
    # Read by the hook below, which sysbuild calls from another scope.
    set_property(GLOBAL PROPERTY TRACEGALE_DEV_KEY TRUE)
  endif()
  if(SB_CONFIG_BOOT_ENCRYPTION AND SB_CONFIG_BOOT_ENCRYPTION_KEY_FILE MATCHES "^${ZEPHYR_MCUBOOT_MODULE_DIR}/")
    message(WARNING
      "Tracegale: this build encrypts its images with MCUboot's public development key: "
      "${SB_CONFIG_BOOT_ENCRYPTION_KEY_FILE}\n"
      "Anyone can decrypt them, so the firmware isn't secret. Create a key of your own, keep it outside the repository, and set "
      "SB_CONFIG_BOOT_ENCRYPTION_KEY_FILE in sysbuild.conf.")
  endif()
endif()

# A device whose MCUboot holds the public development key runs any image signed with it, so it has no protection from a
# server, even a breached one. Tracegale's updates are turned off in such a build, rather than the build failing, so the
# samples still build out of the box; the server refuses those images anyway.
function(tracegale_pre_cmake)
  cmake_parse_arguments(PRE_CMAKE "" "" "IMAGES" ${ARGN})
  get_property(dev_key GLOBAL PROPERTY TRACEGALE_DEV_KEY)
  if(dev_key)
    set_config_bool(${DEFAULT_IMAGE} CONFIG_TRACEGALE_OTA n)
  endif()
endfunction()
