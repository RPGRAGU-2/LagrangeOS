#!/bin/bash
# ============================================================
# Lagrange OS v1.2 - Disk Image Builder
# Creates a bootable 64MB raw .img with GRUB2 + kernel
# No loop device or mount required - uses mtools entirely
# ============================================================
set -e

IMG="lagrange.img"
KERNEL="lagrange.elf"
GRUB_DIR="/usr/lib/grub/i386-pc"
GRUB_CFG="grub/grub.cfg"
IMG_SIZE_MB=64
PART_START=2048
IMG_SECTORS=$((IMG_SIZE_MB * 2048))   # 131072 sectors
PART_SIZE=$((IMG_SECTORS - PART_START)) # 129024 sectors
MIMG="${IMG}@@$((PART_START * 512))"

die() { echo "  [ERR] $*" >&2; exit 1; }
step() { echo "  [IMG] $*"; }

[ -f "$KERNEL" ]   || die "Kernel ELF not found: $KERNEL"
[ -f "$GRUB_CFG" ] || die "GRUB config not found: $GRUB_CFG"
[ -d "$GRUB_DIR" ] || die "GRUB i386-pc dir not found: $GRUB_DIR"

# ── Step 1: Blank raw image ──────────────────────────────────
step "Creating ${IMG_SIZE_MB}MB blank image..."
dd if=/dev/zero of="$IMG" bs=512 count=$IMG_SECTORS status=none

# ── Step 2: MBR partition table ──────────────────────────────
step "Writing MBR partition table..."
python3 scripts/make_mbr.py "$IMG" $PART_START $PART_SIZE

# ── Step 3: Build GRUB core.img ──────────────────────────────
step "Building GRUB core image..."
grub-mkimage \
    --directory "$GRUB_DIR" \
    --prefix    '(hd0,msdos1)/boot/grub' \
    --output    /tmp/lagrange_core.img \
    --format    i386-pc \
    biosdisk part_msdos fat multiboot normal search \
    configfile echo terminal minicmd 2>/dev/null

CORE_SIZE=$(wc -c < /tmp/lagrange_core.img)
CORE_SECS=$(( (CORE_SIZE + 511) / 512 ))
step "  core.img: ${CORE_SIZE} bytes (${CORE_SECS} sectors, max 2047)"
[ $CORE_SECS -lt 2047 ] || die "GRUB core.img too large for MBR gap"

# ── Step 4: GRUB boot.img → MBR (preserve partition table) ──
step "Installing GRUB bootstrap to MBR..."
python3 - << PYEOF
import struct
with open('$GRUB_DIR/boot.img', 'rb') as f:
    boot = bytearray(f.read(512))
# Patch: LBA address of core.img = sector 1
struct.pack_into('<I', boot, 0x5C, 1)
with open('$IMG', 'r+b') as img:
    img.seek(0)
    existing = bytearray(img.read(512))
    existing[:446] = boot[:446]   # code only; keep partition table + sig
    img.seek(0)
    img.write(existing)
print("  boot.img patched + written to MBR sector 0")
PYEOF

# ── Step 5: core.img → sectors 1..N ─────────────────────────
step "Writing GRUB core to sectors 1-${CORE_SECS}..."
dd if=/tmp/lagrange_core.img of="$IMG" bs=512 seek=1 conv=notrunc status=none

# ── Step 6: Format FAT16 with correct cluster size ───────────
# Cluster size = 4 sectors (2KB) keeps total clusters < 65524
step "Formatting FAT16 partition (4 sectors/cluster)..."
mformat \
    -i "$MIMG" \
    -v LAGRANGE \
    -h 16 -s 63 \
    -c 4 \
    :: 2>/dev/null || die "mformat failed"

# Verify cluster count is valid for FAT16
python3 - << PYEOF
import struct, sys
with open('$IMG','rb') as f:
    f.seek($PART_START * 512)
    bpb = f.read(512)
spc  = bpb[13]
rsvd = struct.unpack_from('<H', bpb, 14)[0]
nfat = bpb[16]
fsz  = struct.unpack_from('<H', bpb, 22)[0]
root = struct.unpack_from('<H', bpb, 17)[0]
tot  = struct.unpack_from('<H', bpb, 19)[0] or struct.unpack_from('<I', bpb, 32)[0]
bps  = struct.unpack_from('<H', bpb, 11)[0]
root_secs = (root * 32 + bps - 1) // bps
data_secs = tot - (rsvd + nfat*fsz + root_secs)
clusters  = data_secs // spc
print(f"  FAT16: {clusters} clusters (spc={spc}, max=65524)", flush=True)
if clusters > 65524:
    print("  ERROR: cluster count exceeds FAT16 limit", file=sys.stderr)
    sys.exit(1)
PYEOF

# ── Step 7: Directory structure ──────────────────────────────
step "Creating directory structure..."
mmd -i "$MIMG" ::boot             2>/dev/null || true
mmd -i "$MIMG" ::boot/grub        2>/dev/null || true
mmd -i "$MIMG" ::boot/grub/i386-pc 2>/dev/null || true

# ── Step 8: Kernel ELF ───────────────────────────────────────
step "Copying kernel ($(ls -lh $KERNEL | awk '{print $5}'))..."
mcopy -i "$MIMG" "$KERNEL" ::boot/lagrange.elf

# ── Step 9: GRUB config ──────────────────────────────────────
step "Copying GRUB config..."
mcopy -i "$MIMG" "$GRUB_CFG" ::boot/grub/grub.cfg

# ── Step 10: GRUB modules (bulk + critical overwrite) ────────
step "Copying GRUB modules..."
# Bulk copy - skips files whose 8.3 short names collide
mcopy -i "$MIMG" "$GRUB_DIR"/*.mod ::boot/grub/i386-pc/ 2>/dev/null || true

# Force-copy all critical modules with -o (overwrite)
CRITICAL="fat.mod normal.mod biosdisk.mod multiboot.mod part_msdos.mod
          search.mod configfile.mod echo.mod terminal.mod minicmd.mod
          ls.mod sleep.mod"
for mod in $CRITICAL; do
    [ -f "$GRUB_DIR/$mod" ] && \
        mcopy -o -i "$MIMG" "$GRUB_DIR/$mod" "::boot/grub/i386-pc/$mod" 2>/dev/null || true
done

# Module dependency lists
for lst in moddep.lst command.lst fs.lst; do
    [ -f "$GRUB_DIR/$lst" ] && \
        mcopy -o -i "$MIMG" "$GRUB_DIR/$lst" "::boot/grub/i386-pc/$lst" 2>/dev/null || true
done

# ── Step 11: GRUB font ───────────────────────────────────────
for font_src in "/usr/share/grub/unicode.pf2" "$GRUB_DIR/../fonts/unicode.pf2"; do
    if [ -f "$font_src" ]; then
        mcopy -i "$MIMG" "$font_src" ::boot/grub/unicode.pf2 2>/dev/null || true
        step "Font: $(basename $font_src) copied"
        break
    fi
done

# ── Step 12: Verification ────────────────────────────────────
step "Verifying image contents..."
ERRORS=0
verify_file() {
    mcopy -i "$MIMG" "$1" /tmp/verify_check 2>/dev/null && \
        { rm -f /tmp/verify_check; echo "  ✓ $1"; } || \
        { echo "  ✗ MISSING: $1"; ERRORS=$((ERRORS+1)); }
}
verify_file ::boot/lagrange.elf
verify_file ::boot/grub/grub.cfg
verify_file ::boot/grub/i386-pc/fat.mod
verify_file ::boot/grub/i386-pc/normal.mod
verify_file ::boot/grub/i386-pc/multiboot.mod
verify_file ::boot/grub/i386-pc/biosdisk.mod

[ $ERRORS -eq 0 ] || die "${ERRORS} required file(s) missing from image"

# Final info
IMG_SIZE=$(du -sh "$IMG" | cut -f1)
step "Done: ${IMG} (${IMG_SIZE})"
echo ""
echo "  ── VirtualBox Setup ────────────────────────────────"
echo "  1. New VM: Type=Other, Version=Other/Unknown (32-bit)"
echo "  2. RAM: 32–512 MB"  
echo "  3. Storage: Add Hard Disk → 'Use an existing disk' → lagrange.img"
echo "     (VirtualBox may ask to convert .img to .vdi — choose Keep Existing)"
echo "  4. System: Boot Order → Hard Disk first, disable Floppy"
echo "  5. Start VM"
echo "  ────────────────────────────────────────────────────"
