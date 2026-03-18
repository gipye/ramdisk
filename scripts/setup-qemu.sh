#!/bin/bash
# QEMU VM 자동 세팅 스크립트
# 이 서버 안에서 테스트용 Ubuntu VM을 띄운다
# 사용법: bash scripts/setup-qemu.sh

set -e

UBUNTU_VERSION="24.04"
CLOUD_IMAGE="ubuntu-${UBUNTU_VERSION}-server-cloudimg-amd64.img"
CLOUD_IMAGE_URL="https://cloud-images.ubuntu.com/releases/${UBUNTU_VERSION}/release/${CLOUD_IMAGE}"
VM_DISK="scripts/vm-disk.qcow2"
VM_SEED="scripts/seed.iso"
SSH_PORT=2222
KERNEL_VER=$(uname -r)

check_deps() {
    for cmd in qemu-system-x86_64 qemu-img cloud-localds wget; do
        if ! command -v "$cmd" &>/dev/null; then
            echo "ERROR: $cmd 가 없습니다."
            echo "  sudo apt install qemu-kvm cloud-image-utils wget"
            exit 1
        fi
    done
}

create_seed() {
    echo "cloud-init seed 생성 중..."
    cat > /tmp/user-data << USERDATA
#cloud-config
password: ramdisk
chpasswd: { expire: False }
ssh_pwauth: True
package_update: true
packages:
  - linux-headers-${KERNEL_VER}
  - kmod
  - e2fsprogs
  - xfsprogs
USERDATA

    cat > /tmp/meta-data << METADATA
instance-id: ramdisk-vm
local-hostname: ramdisk-vm
METADATA

    cloud-localds "$VM_SEED" /tmp/user-data /tmp/meta-data
}

download_image() {
    if [ ! -f "scripts/${CLOUD_IMAGE}" ]; then
        echo "Ubuntu ${UBUNTU_VERSION} cloud image 다운로드 중..."
        wget -O "scripts/${CLOUD_IMAGE}" "$CLOUD_IMAGE_URL"
    else
        echo "이미지 이미 있음: scripts/${CLOUD_IMAGE}"
    fi

    if [ ! -f "$VM_DISK" ]; then
        echo "VM 디스크 생성 중 (4GB)..."
        qemu-img create -F qcow2 -b "$(pwd)/scripts/${CLOUD_IMAGE}" \
            -f qcow2 "$VM_DISK" 4G
    fi
}

start_vm() {
    echo "VM 시작 중 (SSH: localhost:${SSH_PORT})..."
    echo "첫 부팅 시 커널 헤더 설치로 2-3분 걸릴 수 있습니다."
    echo ""
    echo "접속 방법: ssh -p ${SSH_PORT} ubuntu@localhost"
    echo "비밀번호: ramdisk"
    echo ""
    qemu-system-x86_64 \
        -m 512M \
        -smp 2 \
        -enable-kvm \
        -nographic \
        -drive file="$VM_DISK",format=qcow2 \
        -drive file="$VM_SEED",format=raw \
        -net nic \
        -net user,hostfwd=tcp::${SSH_PORT}-:22
}

mkdir -p scripts
check_deps
download_image
create_seed
start_vm
