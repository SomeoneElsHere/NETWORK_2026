include MFS/MF_programs_pre.mk
# -------------------------
NAME := testing
COMPILE_SOURCE_FILES = $(DIR_SRC_PROGRAM)/main.cpp $(UTIL_SOURCE_FILES)
RECOMPILE_IF_CHANGED = $(wildcard $(DIR_SRC_PROGRAM)/*.cpp) $(DIR_SRC_PROGRAM)/test_macros.hpp

# -------------------------
include MFS/MF_programs_post.mk
