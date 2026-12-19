# SPDX-License-Identifier: AGPL-3.0-only
#
# VCOMPAT_SANITIZE: "" (off), "address;undefined", or "thread".
# Applied to every target in the project, upstream code included (handoff R4:
# no blanket exclusion of the upstream closure). Sanitizer runs over the full
# suite belong to milestone P5; in P2 this option only exists.

set(VCOMPAT_SANITIZE "" CACHE STRING "Sanitizers: empty, 'address;undefined' or 'thread'")
if(VCOMPAT_SANITIZE)
  if("thread" IN_LIST VCOMPAT_SANITIZE AND "address" IN_LIST VCOMPAT_SANITIZE)
    message(FATAL_ERROR "VCOMPAT_SANITIZE: thread and address cannot be combined")
  endif()
  list(JOIN VCOMPAT_SANITIZE "," _san)
  add_compile_options(-fsanitize=${_san} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${_san})
  message(STATUS "vcompat: sanitizers enabled: ${_san}")
endif()
