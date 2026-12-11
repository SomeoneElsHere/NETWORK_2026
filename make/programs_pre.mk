include make/global.mk

# Adapted from Jankatay's Makefile
MD_DEPS := #lib/libmd/libmd.a lib/libmd/md5.h
MD_FLAGS := #-L./lib/libmd/
MD_LIBS := -lmd

NAME := nil
CPP_VERSION := 17
COMMON_FLAGS := -std=c++$(CPP_VERSION)
COMPILE_FLAGS := -iquote./$(DIR_SRC) #-iquote./$(DIR_LIB)
LINK_FLAGS := $(MD_FLAGS)
LIB_FLAGS := $(MD_LIBS)

DEBUG ?= false
ifeq ($(DEBUG), true)
	COMMON_DEBUG_FLAGS :=
	COMPILE_DEBUG_FLAGS := -D DEBUG_PRINT -g
	LINK_DEBUG_FLAGS :=
	LIB_DEBUG_FLAGS :=
endif

UTIL_SEARCH_DIRECTORIES ?= util \
						   util/networking \
						   util/protocol

UTIL_SOURCE_FILES = $(wildcard $(DIR_SRC)/*.cpp)
# https://www.gnu.org/software/make/manual/html_node/Foreach-Function.html
UTIL_SOURCE_FILES += $(foreach dir,$(UTIL_SEARCH_DIRECTORIES),$(wildcard $(DIR_SRC)/$(dir)/*.cpp))

COMPILE_SOURCE_FILES ?= all
COMPILE_NO_HEADERS ?= main
RECOMPILE_IF_CHANGED ?=

# -- Program-specific directories/names --
# ----------------------------------------
DIR_SRC_PROGRAM = $(DIR_SRC)/$(NAME)
DIR_COPY_PROGRAM = $(DIR_COPY)/$(NAME)
DIR_BUILD_PROGRAM = $(DIR_BUILD)/$(NAME)

EXECUTABLE = $(DIR_BUILD_PROGRAM)/$(NAME)

# == Include this file before setting all options ==