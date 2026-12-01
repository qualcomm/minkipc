# SPDX-License-Identifier: BSD-3-Clause-Clear

add_executable(qcom_secure_log qcom_secure_log.c)
install(TARGETS qcom_secure_log RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
