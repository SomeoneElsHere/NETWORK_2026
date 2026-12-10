include MFS/MF_global.mk

TRACKER := $(DIR_BUILD)/tracker/tracker
PEER := $(DIR_BUILD)/peer/peer
TESTING := $(DIR_BUILD)/testing/testing

PEER_FILES := $(patsubst $(DIR_COPY)/peer/%,$(DIR_BUILD)/peer/%,$(wildcard $(DIR_COPY)/peer/*))
TRACKER_FILES := $(patsubst $(DIR_COPY)/tracker/%,$(DIR_BUILD)/tracker/%,$(wildcard $(DIR_COPY)/tracker/*))

# -- Default build target --
# --------------------------
.PHONY: default
default: copy_tracker_demo copy_peer_demo

.PHONY: copy_tracker_demo
copy_tracker_demo: $(TRACKER)
	cp $(TRACKER) -t .
	cp $(wildcard $(DIR_COPY)/tracker/*) -t .

.PHONY: copy_peer_demo
copy_peer_demo: $(PEER)
	mkdir -p peer1

	cp $(PEER) -t ./peer1
	cp $(wildcard $(DIR_COPY)/peer/*) -t ./peer1

	echo $$'20201\nshared/' > peer1/serverThreadConfig.cfg
	for i in 2 3 4 5 6 7 8 9 10 11 12 13 ; do \
		cp -r peer1 "peer$$i"; \
		echo 2020$$i > "peer$$i/serverThreadConfig.cfg"; \
		echo "shared/" >> "peer$$i/serverThreadConfig.cfg"; \
	done

	mkdir -p peer1/shared peer2/shared
	dd if=/dev/random of=peer1/shared/smol.file bs=5K count=1 # produce a smol file
	dd if=/dev/random of=peer2/shared/big.file bs=5K count=2  # produce a big file

# -- Default clean target --
# --------------------------
.PHONY: clean
clean: clean_all
	rm -f ./tracker
	rm -f $(patsubst $(DIR_COPY)/tracker/%,./%,$(wildcard $(DIR_COPY)/tracker/*))
	rm -f shared/*

	for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 ; do \
		rm -rf ./peer$$i; \
	done

# -- Build Targets --
# -------------------
.PHONY: build_all
build_all: build_tracker build_peer
#	Nothing else to do here.

$(TRACKER): build_tracker

.PHONY: build_tracker
build_tracker:
	$(MAKE) -f MFS/MF_tracker.mk build

$(PEER): build_peer

.PHONY: build_peer
build_peer:
	$(MAKE) -f MFS/MF_peer.mk build

.PHONY: build_testing
build_testing:
	$(MAKE) -f MFS/MF_testing.mk build DEBUG="true"

# -- Build Debug Targets --
# -------------------------
.PHONY: build_all_debug
build_all_debug: build_tracker_debug build_peer_debug
#	Nothing else to do here.

.PHONY: build_tracker_debug
build_tracker_debug:
	$(MAKE) -f MFS/MF_tracker.mk build DEBUG="true"

.PHONY: build_peer_debug
build_peer_debug:
	$(MAKE) -f MFS/MF_peer.mk build DEBUG="true"

# -- Clean Targets --
# -------------------
.PHONY: clean_all
clean_all: clean_tracker clean_peer
	rm -rf $(DIR_BUILD)

.PHONY: clean_tracker
clean_tracker:
	$(MAKE) -f MFS/MF_tracker.mk clean

.PHONY: clean_peer
clean_peer:
	$(MAKE) -f MFS/MF_peer.mk clean

.PHONY: clean_testing
clean_testing:
	$(MAKE) -f MFS/MF_testing.mk clean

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
