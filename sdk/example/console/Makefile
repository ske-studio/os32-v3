OS32_TARGET ?= x86-pc98
SDK_DIR ?= $(HOME)/os32
OS32_SDK ?= $(SDK_DIR)/sdk$(if $(filter ppc-powermac,$(OS32_TARGET)),-ppc)
COMMANDS := hello
OUT := .
include $(OS32_SDK)/command.mk
