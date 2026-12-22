#!/usr/bin/env bash
set -euo pipefail

usage() {
	echo "usage: $0 <profile> <companion|repeater|room-server|bridge> [433|868] [nogps] [nowifi] [voice] [--run]" >&2
	exit 2
}

(( $# >= 2 && $# <= 6 )) || usage

profile=$1
role=$2
variant=""
run=false
no_gps=false
no_wifi=false
voice=false
shift 2
for arg in "$@"; do
	case $arg in
		433|868) [[ -z $variant ]] || usage; variant=$arg ;;
		nogps) no_gps=true ;;
		nowifi) no_wifi=true ;;
		voice) voice=true ;;
		--run) run=true ;;
		*) usage ;;
	esac
done

platform=nrf
format=uf2
chip=""
sysbuild=false
base_conf=""
base_variant=""

case $profile in
	thinknode_m1|thinknode_m3|thinknode_m6|thinknode_m8|t1000_e|heltec_t114|rak4631|xiao_nrf52840|wio_tracker_l1)
		target=$profile
		stem=$profile
		;;
	thinknode_m3_mama)
		target=thinknode_m3
		stem=thinknode_m3
		base_conf=boards/nrf52840/thinknode_m3/mama.conf
		base_variant=mama
		;;
	lilygo_techo)
		target=lilygo_techo
		stem=lilygo_techo
		;;
	rpi_pico)
		target=rpi_pico/rp2040/w
		stem=rpi_pico
		platform=rp2040
		;;
	heltec_v3)
		target=heltec_wifi_lora32_v3/esp32s3/procpu
		stem=heltec_wifi_lora32_v3-esp32s3-procpu
		platform=esp32
		format=esp-sysbuild
		chip=esp32s3
		sysbuild=true
		;;
	heltec_v4)
		target=heltec_wifi_lora32_v4/esp32s3/procpu
		stem=heltec_wifi_lora32_v4-esp32s3-procpu
		platform=esp32
		format=esp-sysbuild
		chip=esp32s3
		sysbuild=true
		;;
	thinknode_m5)
		target=thinknode_m5/esp32s3/procpu
		stem=thinknode_m5-esp32s3-procpu
		platform=esp32
		format=esp-sysbuild
		chip=esp32s3
		sysbuild=true
		;;
	*)
		echo "unknown profile: $profile" >&2
		usage
		;;
esac

confs=""
case $role in
	companion)
		role_tag="companion${base_variant:+-$base_variant}"
		confs=$base_conf
		if [[ -n $variant ]]; then
			if [[ $profile == lilygo_techo && $variant == 433 ]]; then
				confs=boards/nrf52840/lilygo_techo/lilygo_techo_433.conf
				role_tag=companion-433
			elif [[ $profile == heltec_v3 && $variant == 433 ]]; then
				confs=boards/esp32/heltec_wifi_lora32_v3/heltec_v3_433.conf
				role_tag=companion-433
			else
				echo "unsupported companion variant: $profile $variant" >&2
				exit 2
			fi
		fi
		;;
	repeater)
		[[ -z $variant ]] || { echo "repeater variant is not defined" >&2; exit 2; }
		role_tag="repeater${base_variant:+-$base_variant}"
		confs=boards/common/repeater.conf
		[[ -n $base_conf ]] && confs+=";$base_conf"
		;;
	room-server)
		[[ -z $variant ]] || { echo "room-server variant is not defined" >&2; exit 2; }
		role_tag="room-server${base_variant:+-$base_variant}"
		confs=boards/common/room_server.conf
		[[ -n $base_conf ]] && confs+=";$base_conf"
		;;
	bridge)
		[[ $profile == thinknode_m6 || $profile == heltec_v3 ]] || {
			echo "bridge profile is defined only for thinknode_m6 and heltec_v3" >&2
			exit 2
		}
		[[ -n $variant ]] || { echo "bridge requires 433 or 868" >&2; exit 2; }
		role_tag=repeater-bridge-$variant
		if [[ $platform == nrf ]]; then
			[[ $variant == 868 ]] || { echo "thinknode_m6 bridge profile is 868" >&2; exit 2; }
			confs='boards/common/repeater.conf;boards/common/repeater_ble_bridge.conf;boards/common/repeater_ble_bridge_nrf_tx.conf'
		else
			confs='boards/common/repeater.conf;boards/common/repeater_espnow_bridge.conf;boards/common/repeater_ble_bridge_esp32_tx.conf'
			confs+=";boards/esp32/heltec_wifi_lora32_v3/heltec_v3_bridge_${variant}.conf"
		fi
		;;
	*) usage ;;
esac

if $no_gps; then
	confs="${confs:+$confs;}boards/common/no_gps.conf"
	role_tag+=-nogps
fi
if $no_wifi; then
	confs="${confs:+$confs;}boards/common/no_wifi.conf"
	role_tag+=-nowifi
fi
if $voice; then
	confs="${confs:+$confs;}boards/common/voice_clock.conf"
	role_tag+=-voice
fi

build_tag=$role
[[ -n $variant ]] && build_tag+="-$variant"
$no_gps && build_tag+="-nogps"
$no_wifi && build_tag+="-nowifi"
$voice && build_tag+="-voice"
build_dir="builds/${profile}-${build_tag}"
sdk_dir=${ZEPHYR_SDK_INSTALL_DIR:-"$PWD/zephyr-sdk-1.0.1"}
ccache_dir=${CCACHE_DIR:-"${TMPDIR:-/tmp}/zephcore-ccache"}
cmd=(./.venv/bin/west build -d "$build_dir" -b "$target" zephcore --pristine)
$sysbuild && cmd+=(--sysbuild)
extra_cmake=()
[[ -n $confs ]] && extra_cmake+=("-DEXTRA_CONF_FILE=$confs")
[[ ${#extra_cmake[@]} -gt 0 ]] && cmd+=(-- "${extra_cmake[@]}")

echo "board:    $target"
echo "role:     $role_tag"
echo "build:    $build_dir"
echo "artifact: firmware/${stem}-${role_tag}-<commit>"
printf 'command:  ZEPHYR_SDK_INSTALL_DIR=%q CCACHE_DIR=%q' \
	"$sdk_dir" "$ccache_dir"
printf ' %q' "${cmd[@]}"
printf '\n'

if ! $run; then
	echo "plan only; rerun with --run after confirmation"
	exit 0
fi

export ZEPHYR_SDK_INSTALL_DIR="$sdk_dir"
export CCACHE_DIR="$ccache_dir"
"${cmd[@]}"
scripts/package_firmware.sh "$build_dir" "$stem" "$role_tag" "$format" "$chip"
