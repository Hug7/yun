# Conan provider 包装层：只补 CMake/Conan 无法自动推断的设置。
#
# 注意：不要在这里设置 CONAN_HOST_PROFILE，否则会覆盖 provider 自动生成的
# tools.build:compiler_executables（非 MSVC 工具链构建依赖包时需要）。

set(_yun_conan_args "--build=missing")
if(DEFINED CONAN_INSTALL_ARGS)
  set(_yun_conan_args ${CONAN_INSTALL_ARGS})
endif()

list(APPEND _yun_conan_args "-s" "compiler.cppstd=20")

set(CONAN_INSTALL_ARGS "${_yun_conan_args}" CACHE STRING "" FORCE)

include("${CMAKE_CURRENT_LIST_DIR}/../conan_provider.cmake")
