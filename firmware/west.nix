
{ lib, runCommand, lndir, fetchgit, fetchurl }:

runCommand "west-workspace" {
nativeBuildInputs = [ lndir ];
} ''

    mkdir -p "$out"/'firmware'
    lndir -silent \
        ${lib.escapeShellArg ("${../firmware}")} \
        "$out"/'firmware'

    mkdir -p "$out"/'zephyr'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/lopsided98/zephyr";
            rev = "3d7d97a66fb13312b12e8e6b68a8345ee8dd98b8";
            branchName = "manifest-rev";
            hash = "sha256-RmTGNW1G6fXU+YmyuVzYrhr/2G9TeklRcgseP7ZEk0c=";
        })} \
        "$out"/'zephyr'

    mkdir -p "$out"/'tools/west-nix'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/lopsided98/west-nix";
            rev = "e87584e4b546a8d1dcb078394963d6acf50b20d0";
            branchName = "manifest-rev";
            hash = "sha256-w/otl6OshYbESYc9ujvpAE0DHWsYlHl+r+Qg1ycBSOg=";
        })} \
        "$out"/'tools/west-nix'

    mkdir -p "$out"/'tools/bsim/components'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/BabbleSim/base";
            rev = "68baf150660213d67c29acb14bf9fccecf4612eb";
            branchName = "manifest-rev";
            hash = "sha256-9ScqN08Ub/SFbZXJs8Om+EpL277Z8+qiNm/01GDQUks=";
        })} \
        "$out"/'tools/bsim/components'

    mkdir -p "$out"/'tools/bsim/components/ext_2G4_channel_NtNcable'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/BabbleSim/ext_2G4_channel_NtNcable";
            rev = "20a38c997f507b0aa53817aab3d73a462fff7af1";
            branchName = "manifest-rev";
            hash = "sha256-bh65lHKQ68vBT55Y/TOSC7csNDZ6+1ew+K7eR9Blrxk=";
        })} \
        "$out"/'tools/bsim/components/ext_2G4_channel_NtNcable'

    mkdir -p "$out"/'tools/bsim/components/ext_2G4_libPhyComv1'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/BabbleSim/ext_2G4_libPhyComv1";
            rev = "27eb408f952182a646eac1abb7dc12b7b565655b";
            branchName = "manifest-rev";
            hash = "sha256-Rx0yYJszjy9zjrfKc2rt2rqvAo6MQJHesR5xmmkXRrg=";
        })} \
        "$out"/'tools/bsim/components/ext_2G4_libPhyComv1'

    mkdir -p "$out"/'tools/bsim/components/ext_2G4_modem_magic'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/BabbleSim/ext_2G4_modem_magic";
            rev = "d8281acb634895c8a769489c27146bdfe1a54938";
            branchName = "manifest-rev";
            hash = "sha256-uCz9r8ADQ8lF80XsuKzOBp+u2mV6L+Cr5C1omqr7tAA=";
        })} \
        "$out"/'tools/bsim/components/ext_2G4_modem_magic'

    mkdir -p "$out"/'tools/bsim/components/ext_2G4_phy_v1'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/BabbleSim/ext_2G4_phy_v1";
            rev = "b0e49ae3dd4d6d0f2286fd1392cee1b5206f5bbc";
            branchName = "manifest-rev";
            hash = "sha256-ZNQKNXiZ8jBVJU4rSxU9Z8CXGIH63a4+ChNZrHUpU3s=";
        })} \
        "$out"/'tools/bsim/components/ext_2G4_phy_v1'

    mkdir -p "$out"/'tools/bsim'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/babblesim-manifest";
            rev = "0673623452f0a3cb50b7563c32ac7683304cb6fc";
            branchName = "manifest-rev";
            hash = "sha256-KiPAzOG6rIjpDdNtjM2dGzx07hlKdxKl6Q8lVNfAhE8=";
        })} \
        "$out"/'tools/bsim'

    mkdir -p "$out"/'modules/hal/cmsis_6'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/CMSIS_6";
            rev = "1c1840af7a7e757d6e2fec3ddb0e5ce0dfcc93c8";
            branchName = "manifest-rev";
            hash = "sha256-IiE4Wzh1aWgPI589n7CaoDM8l25KtrRsGwUF0r74b18=";
        })} \
        "$out"/'modules/hal/cmsis_6'

    mkdir -p "$out"/'modules/fs/fatfs'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/fatfs";
            rev = "4f60a12c58c3de4246857ad87c40239ecd93349b";
            branchName = "manifest-rev";
            hash = "sha256-xJ4NabPhqIirDq7f9BJGMgu9RMBoWIwJvCbF4BQQgKA=";
        })} \
        "$out"/'modules/fs/fatfs'

    mkdir -p "$out"/'modules/hal/nordic'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/hal_nordic";
            rev = "c708b9fe1b7a36090c468374811a6e934b97e54a";
            branchName = "manifest-rev";
            hash = "sha256-/af8IFaB0hFslYDWcfJ509edGlLHgD6M9fPsksicKPs=";
        })} \
        "$out"/'modules/hal/nordic'

    mkdir -p "$out"/'modules/lib/hostap'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/hostap";
            rev = "33921a8a77c56bddfe196a11935009cededc3bb3";
            branchName = "manifest-rev";
            hash = "sha256-kjSqLKD1iySmcLqwz+iisLE0Q8KJCLefuRStT5mJOVo=";
        })} \
        "$out"/'modules/lib/hostap'

    mkdir -p "$out"/'modules/hal/libmetal'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/libmetal";
            rev = "77237e9748212796a8f93a33689ce935fb9c81c2";
            branchName = "manifest-rev";
            hash = "sha256-gElFOVckGshu+EFIwtA1qHQE3Wzy8ZkG2QVuU9Qs2Qo=";
        })} \
        "$out"/'modules/hal/libmetal'

    mkdir -p "$out"/'modules/crypto/mbedtls'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/mbedtls";
            rev = "c43f34b93797e81fd0257c30004dcd0ae332ae51";
            branchName = "manifest-rev";
            hash = "sha256-jUvtMDot7/Y8geDqNkoNRcaveWLPV8dGslwlCfAOqNk=";
        })} \
        "$out"/'modules/crypto/mbedtls'

    mkdir -p "$out"/'tools/net-tools'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/net-tools";
            rev = "96ecb88c982812d48564d319cf7d9a0709c85c70";
            branchName = "manifest-rev";
            hash = "sha256-8/uWADMo5K1YQCYC3RF6yuAi7OUcKpBm3v4tE+fGXUc=";
        })} \
        "$out"/'tools/net-tools'

    mkdir -p "$out"/'modules/bsim_hw_models/nrf_hw_models'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/nrf_hw_models";
            rev = "50187f3879ffaafc171d364490bead27557f5192";
            branchName = "manifest-rev";
            hash = "sha256-CXeEjWyy9BG6B9872kP1ovtfBnMTuRvjNuA+D9f/fOY=";
        })} \
        "$out"/'modules/bsim_hw_models/nrf_hw_models'

    mkdir -p "$out"/'modules/lib/nrf_wifi'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/nrf_wifi";
            rev = "fc0872109ec4c006d32843a202b129db33cf16b9";
            branchName = "manifest-rev";
            hash = "sha256-V1ojJV1SP8XnmUuGVbkWjdyiVdTsUbi2HpeCO8Okq9s=";
        })} \
        "$out"/'modules/lib/nrf_wifi'

    mkdir -p "$out"/'modules/lib/open-amp'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/open-amp";
            rev = "01032a8a7bdfdd541686f5dfa3671e602b9fcbff";
            branchName = "manifest-rev";
            hash = "sha256-OjExPkq8upjiEzHsBgUOmCxSu0zUqlXwl7Qr20Y3ODI=";
        })} \
        "$out"/'modules/lib/open-amp'

    mkdir -p "$out"/'modules/lib/picolibc'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/picolibc";
            rev = "01254932e8e81085817ed61fd858648584ffe37c";
            branchName = "manifest-rev";
            hash = "sha256-fnqYMlO7u0h8ERUxDarnaEBuQCaZOeSPeG1rcCxLy3o=";
        })} \
        "$out"/'modules/lib/picolibc'

    mkdir -p "$out"/'modules/crypto/tf-psa-crypto'
    lndir -silent \
        ${lib.escapeShellArg (
        fetchgit {
            url = "https://github.com/zephyrproject-rtos/tf-psa-crypto";
            rev = "765af96a20a2b408474dcd950372ba9af4d26b62";
            branchName = "manifest-rev";
            hash = "sha256-/TE5i1wocpwhiKsn1wdtCYhJYusJWrcWiQA7bng0+hs=";
        })} \
        "$out"/'modules/crypto/tf-psa-crypto'

    mkdir -p "$out"/'modules/hal/nordic/zephyr/blobs/suit/bin'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/938b057dcefe9ebeb1554f4c448cee5ecdf965ae/suit/bin/suit_manifest_starter.hex";
            hash = "sha256:7671d284ae8a7b3d7222f6869d5efd8b1efb1633ad752104ee9317476bf3566a";
        })} \
        "$out"/'modules/hal/nordic/zephyr/blobs/suit/bin/suit_manifest_starter.hex'

    mkdir -p "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/default'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/c26ada267b2966bdcb31a0ee8a9f54ddf2cce50a/nrf_wifi/bin/zephyr/default/nrf70.bin";
            hash = "sha256:f9d62080c91b8daf6f631e78070064c0c89ddad9a181c2c286e21e4382ed0afc";
        })} \
        "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/default/nrf70.bin'

    mkdir -p "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/scan_only'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/c26ada267b2966bdcb31a0ee8a9f54ddf2cce50a/nrf_wifi/bin/zephyr/scan_only/nrf70.bin";
            hash = "sha256:a07658f4460e300dc268a151dab22fde083d4222cf8bcf8653191d72f6314072";
        })} \
        "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/scan_only/nrf70.bin'

    mkdir -p "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/radio_test'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/c26ada267b2966bdcb31a0ee8a9f54ddf2cce50a/nrf_wifi/bin/zephyr/radio_test/nrf70.bin";
            hash = "sha256:b4af80b5afbea6794915d65f0dfb9c9333df9fe142cece4ab480fff6ab6a09f1";
        })} \
        "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/radio_test/nrf70.bin'

    mkdir -p "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/system_with_raw'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/c26ada267b2966bdcb31a0ee8a9f54ddf2cce50a/nrf_wifi/bin/zephyr/system_with_raw/nrf70.bin";
            hash = "sha256:83672d8fe35314a5449b29ef72b54997c101c81ab291192690a268e3c3cf0b05";
        })} \
        "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/system_with_raw/nrf70.bin'

    mkdir -p "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/offloaded_raw_tx'
    ln -s \
        ${lib.escapeShellArg (
        fetchurl {
            url = "https://github.com/nrfconnect/sdk-nrfxlib/raw/c26ada267b2966bdcb31a0ee8a9f54ddf2cce50a/nrf_wifi/bin/zephyr/offloaded_raw_tx/nrf70.bin";
            hash = "sha256:e09e9d3fa519c22e92664c846e5d8c355af7f56e49bc4eb84c7a1619b25e8ee6";
        })} \
        "$out"/'modules/lib/nrf_wifi/zephyr/blobs/wifi_fw_bins/offloaded_raw_tx/nrf70.bin'

cat << EOF > "$out/.zephyr-env"
export ZEPHYR_BASE=${lib.escapeShellArg "${placeholder "out"}/zephyr"}
export ZEPHYR_MODULES=${lib.escapeShellArg "${placeholder "out"}/firmware;${placeholder "out"}/modules/hal/cmsis_6;${placeholder "out"}/modules/fs/fatfs;${placeholder "out"}/modules/hal/nordic;${placeholder "out"}/modules/lib/hostap;${placeholder "out"}/modules/hal/libmetal;${placeholder "out"}/modules/crypto/mbedtls;${placeholder "out"}/modules/bsim_hw_models/nrf_hw_models;${placeholder "out"}/modules/lib/nrf_wifi;${placeholder "out"}/modules/lib/open-amp;${placeholder "out"}/modules/lib/picolibc;${placeholder "out"}/modules/crypto/tf-psa-crypto"}
export ZEPHYR_BUILD_VERSION=${lib.escapeShellArg "v4.5.0-4-g3d7d97a66fb1"}
EOF
''
