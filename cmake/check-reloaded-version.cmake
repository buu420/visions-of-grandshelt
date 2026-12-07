# Fails when the Reloaded package config names a different version than project().
# config/reloaded-mod.json is not generated because .gitattributes pins its bytes.
file(READ "${CONFIG}" json)
string(JSON mod_version GET "${json}" ModVersion)
if(NOT mod_version STREQUAL VERSION)
  message(FATAL_ERROR "config/reloaded-mod.json ModVersion is ${mod_version}, but CMakeLists.txt project() is ${VERSION}.")
endif()
