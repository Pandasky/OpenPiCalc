#pragma once
#include <stdint.h>

// Target properties used by Giac's headers.
#define SIZEOF_VOID_P __SIZEOF_POINTER__
#define SIZEOF_INT __SIZEOF_INT__
#define SIZEOF_LONG __SIZEOF_LONG__
#define SIZEOF_LONG_LONG __SIZEOF_LONG_LONG__
#define VERSION "2.0.0"
#define BF2GMP 1
#define HAVE_SSTREAM 1
#define HAVE_NO_HOME_DIRECTORY 1
#define HAVE_NO_PWD_H 1
#define HAVE_UNISTD_H 1
#define HAVE_NO_SYS_RESOURCE_WAIT_H 1
#ifdef _WIN32
#define HAVE_NO_SYS_TIMES_H 1
#else
#define HAVE_ALLOCA_H 1
#define HAVE_SYS_TIME_H 1
#endif
