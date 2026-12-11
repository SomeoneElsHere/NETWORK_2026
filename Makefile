include make/global.mk

TRACKER := $(DIR_BUILD)/tracker/tracker
PEER := $(DIR_BUILD)/peer/peer
TESTING := $(DIR_BUILD)/testing/testing

PEER_FILES := $(patsubst $(DIR_COPY)/peer/%,$(DIR_BUILD)/peer/%,$(wildcard $(DIR_COPY)/peer/*))
TRACKER_FILES := $(patsubst $(DIR_COPY)/tracker/%,$(DIR_BUILD)/tracker/%,$(wildcard $(DIR_COPY)/tracker/*))

# -- Default build target --
# --------------------------
.PHONY: default
default: copy_tracker_demo copy_peer_demo

# -- Default clean target --
# --------------------------
.PHONY: clean
clean: clean_all clean_tracker_demo clean_peer_demo

# -- Tracker demonstration targets --
# -----------------------------------
COPIED_TRACKER_FILES = $(TRACKER_FILES:$(DIR_BUILD)/tracker/%=./%)

.PHONY: copy_tracker_demo
copy_tracker_demo: ./tracker $(COPIED_TRACKER_FILES)

./tracker: $(TRACKER)
	cp $(TRACKER) -t .

$(COPIED_TRACKER_FILES): ./%: $(DIR_BUILD)/tracker/%
	cp -rf $< $@

.PHONY: clean_tracker_demo
clean_tracker_demo:
	rm -f ./tracker
	rm -rf $(COPIED_TRACKER_FILES)

# -- Peer demonstration targets --
# --------------------------------
COPIED_PEER_FILES = $(PEER_FILES:$(DIR_BUILD)/peer/%=./peer1/%) ./peer1/peer
PEER_COUNT ?= 1

.PHONY: copy_peer_demo
copy_peer_demo: $(COPIED_PEER_FILES)

$(COPIED_PEER_FILES): ./peer1/%: $(DIR_BUILD)/peer/% | ./peer1
	rm -rf ./peer1/*
	cp -rf $< ./peer1

ifneq ($(PEER_COUNT),1)
	make/peer_copy.sh "$(MAKE) copy" $(PEER_COUNT)
endif

./peer1:
	mkdir $@

.PHONY: clean_peer_demo
clean_peer_demo:
ifneq ($(PEER_COUNT),1)
	make/peer_copy.sh "$(MAKE) clean" $(PEER_COUNT)
endif
	rm -rf ./peer1

# -- Build Targets --
# -------------------
.PHONY: build_all
build_all: build_tracker build_peer
#	Nothing else to do here.

$(TRACKER_FILES) $(TRACKER): build_tracker

.PHONY: build_tracker
build_tracker:
	$(MAKE) -f make/tracker.mk build

$(PEER_FILES) $(PEER): build_peer

.PHONY: build_peer
build_peer:
	$(MAKE) -f make/peer.mk build

.PHONY: build_testing
build_testing:
	$(MAKE) -f make/testing.mk build DEBUG="true"

# -- Build Debug Targets --
# -------------------------
.PHONY: build_all_debug
build_all_debug: build_tracker_debug build_peer_debug
#	Nothing else to do here.

.PHONY: build_tracker_debug
build_tracker_debug:
	$(MAKE) -f make/tracker.mk build DEBUG="true"

.PHONY: build_peer_debug
build_peer_debug:
	$(MAKE) -f make/peer.mk build DEBUG="true"

# -- Clean Targets --
# -------------------
.PHONY: clean_all
clean_all: clean_tracker clean_peer
	rm -rf $(DIR_BUILD)
	
.PHONY: clean_tracker
clean_tracker:
	$(MAKE) -f make/tracker.mk clean
	
.PHONY: clean_peer
clean_peer:
	$(MAKE) -f make/peer.mk clean

.PHONY: clean_testing
clean_testing:
	$(MAKE) -f make/testing.mk clean

# -- Run Targets --
# -----------------
.PHONY: run_tracker
run_tracker: $(TRACKER)
	cd $(DIR_BUILD)/tracker && ./tracker

.PHONY: run_peer
run_peer: $(PEER)
	cd $(DIR_BUILD)/peer && ./peer

.PHONY: run_testing
run_testing: $(TESTING)
	cd $(DIR_BUILD)/testing && ./testing

.PHONY: debug_testing
debug_testing: $(TESTING)
	cd $(DIR_BUILD)/testing && gdb ./testing
