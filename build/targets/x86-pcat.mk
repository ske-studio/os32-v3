# Standalone compile probe. Never select a product image here.
ifneq ($(ARCH)/$(PLATFORM)/$(MAKECMDGOALS),x86/pcat/common-compile)
$(error expected ARCH=x86 PLATFORM=pcat common-compile)
endif

.PHONY: common-compile
common-compile:
	python3 -B tests/infra/x86_pcat_common_compile.py pcat probe
