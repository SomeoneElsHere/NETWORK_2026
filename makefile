# -- Configuration options --
# ---------------------------
SRC_DIR = src
BUILD_DIR = build
CPP_VERSION = 17
COMMON_FLAGS = -g -std=c++$(CPP_VERSION)

PEER_EXE = $(BUILD_DIR)/peer
TRACKER_EXE = $(BUILD_DIR)/tracker

EXE_NAMES = $(PEER_EXE) $(TRACKER_EXE)

# -- Command formatting --
# ------------------------

# Command format prefixes
COMPILE = g++ $(COMMON_FLAGS) -c -g
LINK = g++ $(COMMON_FLAGS) -o
LIBS = -lmd #TODO: check this with TA/professor, look at lib/util.hpp for more info

# -- Main compile target --
# -------------------------

# Ensure all executables are built when running "make"
all: $(EXE_NAMES)
	mkdir peer1 || true
	mkdir peer2 || true
	mkdir peer3 || true
	cp $(BUILD_DIR)/peer peer1/peer
	echo "hello, world" > peer1/music.mp4
	echo "hello, world!" > peer2/movie.avi
	cp $(BUILD_DIR)/peer peer2/peer
	cp $(BUILD_DIR)/peer peer3/peer
	cp $(BUILD_DIR)/tracker ./tracker

# -- Utility code --
# ------------------

DIR_SRC_UTIL = $(SRC_DIR)/util
DIR_BUILD_UTIL = $(BUILD_DIR)/util

UTIL_SEARCH_DIRECTORIES = util \
						  util/networking \
						  util/protocol

# https://www.gnu.org/software/make/manual/html_node/Foreach-Function.html
UTIL_SOURCE_FILES = $(foreach dir,$(UTIL_SEARCH_DIRECTORIES),$(wildcard $(SRC_DIR)/$(dir)/*.cpp))
UTIL_OBJS = $(UTIL_SOURCE_FILES:$(SRC_DIR)/%.cpp=$(BUILD_DIR)/%.out)

# https://www.gnu.org/software/make/manual/make.html#Secondary-Expansion
# Compile (without linking) every utility .cpp file, ensuring their respective .hpp file exists
.SECONDEXPANSION:
$(DIR_BUILD_UTIL)/%.out: $(DIR_SRC_UTIL)/%.cpp $(DIR_SRC_UTIL)/%.hpp | $$(@D)
	$(COMPILE) $< -o $@

# Create each required utility subdirectory if needed by files
$(UTIL_SEARCH_DIRECTORIES:%=$(BUILD_DIR)/%): $(BUILD_DIR)/%:
	mkdir $@

# -- Peer program --
# ------------------
PEER_OBJS = $(BUILD_DIR)/peer.out $(UTIL_OBJS)

# Main executable
$(BUILD_DIR)/peer: $(PEER_OBJS)
	$(LINK) $(PEER_EXE) $(PEER_OBJS) $(LIBS)

# peer.out
$(BUILD_DIR)/peer.out: $(SRC_DIR)/peer.cpp
	$(COMPILE) $(SRC_DIR)/peer.cpp -o $(BUILD_DIR)/peer.out -lmd

# -- Tracker program --
# ---------------------
TRACKER_OBJS = $(BUILD_DIR)/tracker.out $(UTIL_OBJS)

# Main executable
$(BUILD_DIR)/tracker: $(TRACKER_OBJS)
	$(LINK) $(TRACKER_EXE) $(TRACKER_OBJS) $(LIBS)

# tracker.out
$(BUILD_DIR)/tracker.out: $(SRC_DIR)/tracker.cpp
	$(COMPILE) $(SRC_DIR)/tracker.cpp -o $(BUILD_DIR)/tracker.out

# -- Additional Actions --
# ------------------------

# Run tracker in background, wait one second, then run peer
.PHONY: run
run: $(EXE_NAMES)
	$(TRACKER_EXE) & sleep 1; $(PEER_EXE)

# Clean the build folder
.PHONY: clean
clean:
	rm -rf $(BUILD_DIR)/*
	rm -rf peer1/
	rm -rf peer2/
	rm -rf peer3/
	rm ./tracker
