PEER_IND ?= 2

PEER_DIR = ./peer$(PEER_IND)
COPY_FILES = $(wildcard ./peer1/*)
TO_FILES = $(COPY_FILES:./peer1/%=$(PEER_DIR)/%)

.PHONY: copy
copy: $(TO_FILES)

# Create a new serverThreadConfig.cfg instead of copying it
SRVR_CFG = serverThreadConfig.cfg
$(PEER_DIR)/$(SRVR_CFG):
	rm -f $(PEER_DIR)/$(SRVR_CFG)
	touch $(PEER_DIR)/$(SRVR_CFG)
	echo $$((10100 + $(PEER_IND))) >> $(PEER_DIR)/$(SRVR_CFG)
	tail -n 1 ./peer1/$(SRVR_CFG) >> $(PEER_DIR)/$(SRVR_CFG)

# Copy all other files directly
$(PEER_DIR)/%: ./peer1/% | $(PEER_DIR)
	cp -rf $< $(PEER_DIR)

# Create the peer directory if it doesn't exist
$(PEER_DIR):
	mkdir $(PEER_DIR)

# Delete all peer copy's files
.PHONY: clean
clean:
	rm -rf $(PEER_DIR)