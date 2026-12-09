# == Include this file after setting all options ==

# -- Command formatting --
# ------------------------
COMPILE := g++ \
			$(COMMON_FLAGS) \
			$(COMMON_DEBUG_FLAGS) \
			$(COMPILE_FLAGS) \
			$(COMPILE_DEBUG_FLAGS) \
			-c
			
LINK := g++ \
			$(COMMON_FLAGS) \
			$(COMMON_DEBUG_FLAGS) \
			$(LINK_FLAGS) \
			$(LINK_DEBUG_FLAGS) \
			-o

# -- Common build targets --
# --------------------------
$(DIR_BUILD):
	mkdir -p $(DIR_BUILD)

# Compile (without linking) each .cpp file
$(DIR_BUILD)/%.out: $(DIR_SRC)/%.cpp $(DIR_SRC)/%.hpp | $(DIR_BUILD)
	$(COMPILE) $< -o $@

# -- Utility build target --
# --------------------------
DIR_SRC_UTIL = $(DIR_SRC)/util
DIR_BUILD_UTIL = $(DIR_BUILD)/util

# https://www.gnu.org/software/make/manual/make.html#Secondary-Expansion
# Compile (without linking) every utility .cpp file, ensuring their respective .hpp file exists
.SECONDEXPANSION:
$(DIR_BUILD_UTIL)/%.out: $(DIR_SRC_UTIL)/%.cpp $(DIR_SRC_UTIL)/%.hpp | $$(@D)
	$(COMPILE) $< -o $@

# Create each required utility subdirectory if needed by files
$(UTIL_SEARCH_DIRECTORIES:%=$(DIR_BUILD)/%): $(DIR_BUILD)/%:
	mkdir -p $@

# Ensure utility build directory exists
#$(DIR_BUILD_UTIL): 
#	mkdir -p $(DIR_BUILD_UTIL)

# -- Required .out files and extra, copied files --
# -------------------------------------------------
ifeq ($(COMPILE_SOURCE_FILES), all)

# Compile all source files found in source directory
REQ_OBJS := $(wildcard $(DIR_SRC_PROGRAM)/*.cpp) \
			$(UTIL_SOURCE_FILES)

REQ_OBJS := $(filter-out $(DIR_SRC_PROGRAM)/main.cpp, $(REQ_OBJS))
REQ_OBJS := $(REQ_OBJS:$(DIR_SRC)/%.cpp=$(DIR_BUILD)/%.out) \
			$(DIR_BUILD_PROGRAM)/main.out
else
# Compile only specified source files
REQ_OBJS := $(filter-out $(DIR_SRC_PROGRAM)/main.cpp, $(COMPILE_SOURCE_FILES))
REQ_OBJS := $(COMPILE_SOURCE_FILES:$(DIR_SRC)/%.cpp=$(DIR_BUILD)/%.out) \
			$(DIR_BUILD_PROGRAM)/main.out
endif

REQ_COPY := $(wildcard $(DIR_COPY_PROGRAM)/*)
REQ_COPY := $(REQ_COPY:$(DIR_COPY_PROGRAM)/%=$(DIR_BUILD_PROGRAM)/%)

# -- Executable build target --
# -----------------------------
.PHONY: build
build: $(EXECUTABLE)

# Build executable
$(EXECUTABLE): $(REQ_OBJS) | $(REQ_COPY) $(DIR_BUILD_PROGRAM)
	$(LINK) $@ $^ $(LIB_FLAGS) $(LIB_DEBUG_FLAGS)

ifeq ($(COMPILE_NO_HEADERS), main)
# Compile main.cpp file without linking; main does not require a .hpp file because it is only supposed
# to contain a main() method and any utility definitions/declarations that are used only by it.
$(DIR_BUILD_PROGRAM)/main.out: $(DIR_SRC_PROGRAM)/main.cpp $(RECOMPILE_IF_CHANGED) | $(DIR_BUILD_PROGRAM)
	$(COMPILE) $< -o $@

# Compile (without linking) every other .cpp file, ensuring their respective .hpp file exists
$(DIR_BUILD_PROGRAM)/%.out: $(DIR_SRC_PROGRAM)/%.cpp $(DIR_SRC_PROGRAM)/%.hpp $(RECOMPILE_IF_CHANGED) | $(DIR_BUILD_PROGRAM)
	$(COMPILE) $< -o $@
else
COMPILE_ALONE := $(filter $(DIR_BUILD_PROGRAM)/%.cpp, $(COMPILE_NO_HEADERS))
COMPILE_WITH_HEADERS := $(filter $(DIR_BUILD_PROGRAM)/%.cpp, \
								 $(filter-out $(COMPILE_NO_HEADERS), $(COMPILE_SOURCE_FILES)))

# Compile (without linking) every standalone .cpp file
$(COMPILE_ALONE): $(DIR_BUILD_PROGRAM)/%.out: $(DIR_SRC_PROGRAM)/%.cpp $(DIR_SRC_PROGRAM)/%.hpp $(RECOMPILE_IF_CHANGED) | $(DIR_BUILD_PROGRAM)
	$(COMPILE) $< -o $@

# Compile (without linking) every header-included .cpp file, ensuring their respective .hpp file exists
$(COMPILE_WITH_HEADERS): $(DIR_BUILD_PROGRAM)/%.out: $(DIR_SRC_PROGRAM)/%.cpp $(DIR_SRC_PROGRAM)/%.hpp $(RECOMPILE_IF_CHANGED) | $(DIR_BUILD_PROGRAM)
	$(COMPILE) $< -o $@
endif

# Copy extra files to build directory
$(DIR_BUILD_PROGRAM)/%: $(DIR_COPY_PROGRAM)/% | $(DIR_BUILD_PROGRAM)
	cp -r $< $@

# Ensure build directory exists
$(DIR_BUILD_PROGRAM): 
	mkdir -p $(DIR_BUILD_PROGRAM)

# -- Clean target --
# ------------------
.PHONY: clean
clean:
	rm -f $(EXECUTABLE) $(REQ_COPY)
	rm -rdf $(DIR_BUILD_PROGRAM)