#!/usr/bin/env bash
# Cartridge identity for the builds and releases.
#
# Super Dodge Ball has two first-class cartridges -- the USA original and the
# Japanese Nekketsu Koukou Dodgeball-bu -- and every release script used to
# hardcode the USA one: the ROM path, the recompiler config, the SHA-1 the
# preflight checks, and the name the README and the archive print. A Japanese
# release was therefore four independent edits that could drift apart, and the
# first one to drift would be the SHA-1: build a JP release from a tree that
# still named the USA ROM and the preflight would pass, the build would
# recompile the wrong cartridge, and the artifact would be a USA binary
# wearing a Japanese name.
#
# Source this and call `cartridge_spec <tag>`, which prints six lines on
# stdout -- ROM path, game config, SHA-1, display name, tag and slug -- all
# RELATIVE to the repository root. Paths may contain spaces, so the caller
# reads them with `mapfile` rather than word-splitting.
#
#   cartridge_spec usa
#   cartridge_spec jp
#
# The tag is also what the release notes are named per cartridge. The slug is
# what the archive names carry: a USA release is
# super-dodge-ball-recomp-<version>-<platform>-<arch>, a Japanese release is
# nekketsu-koukou-dodgeball-bu-<version>-<platform>-<arch>, so a Japanese
# release is never confused with a USA one.
cartridge_spec() {
	case "$1" in
		usa)
			printf '%s\n' \
				"roms/Super Dodge Ball (USA).nes" \
				"src/game.toml" \
				"75dad8b461864ddd396c75bdb68378bb2bc47d99" \
				"Super Dodge Ball (USA)" \
				"usa" \
				"super-dodge-ball-recomp"
			;;
		jp)
			printf '%s\n' \
				"roms/Nekketsu Koukou Dodgeball-bu (Japan).nes" \
				"src/game.jp.toml" \
				"a18badb09635b1d90ec574defc2742fb1d9ca7d3" \
				"Nekketsu Koukou Dodgeball-bu (Japan)" \
				"jp" \
				"nekketsu-koukou-dodgeball-bu"
			;;
		*)
			echo "cartridge_spec: unknown cartridge '$1' (usa|jp)" >&2
			return 2
			;;
	esac
}