include make/programs_pre.mk
# -------------------------
NAME := testing
COMPILE_SOURCE_FILES = $(DIR_SRC_PROGRAM)/main.cpp $(UTIL_SOURCE_FILES) $(DIR_SRC)/peer/file_downloader.cpp
RECOMPILE_IF_CHANGED = $(wildcard $(DIR_SRC_PROGRAM)/*.cpp) $(DIR_SRC_PROGRAM)/test_macros.hpp $(DIR_SRC)/peer/file_downloader.hpp $(DIR_SRC)/peer/file_downloader.cpp

# -------------------------
include make/programs_post.mk