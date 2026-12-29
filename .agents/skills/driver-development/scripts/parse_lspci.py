#!/usr/bin/env python3
"""Parse lspci output and triage entries into VictoriOS driver-development targets."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from dataclasses import dataclass

_LSPCI_LINE_RE = re.compile(
    r"^(?P<bdf>(?:[0-9a-fA-F]{4}:)?[0-9a-fA-F]{2}:[0-9a-fA-F]{2}\.[0-7])\s+"
    r"(?P<pci_class>[^:\[]+?)"
    r"(?:\s+\[(?P<class_hex>[0-9a-fA-F]{4})\])?:\s+"
    r"(?P<desc>.+?)"
    r"(?:\s+\(rev\s+(?P<rev>[0-9a-fA-F]{2})\))?$"
)
_PCI_IDS_RE = re.compile(r"\[([0-9a-fA-F]{4}):([0-9a-fA-F]{4})\]")
_CHIPSET_RE = re.compile(r"\b([A-Za-z]\d{3}|ICH\d+|Q35|82\d{3}[A-Za-z0-9]*)\b")
_MODEL_RE = re.compile(r"\b([A-Za-z]\d{3,4}[A-Za-z]?|\d{5}[A-Za-z]{0,2}|Virtio)\b")
_INSTANCE_RE = re.compile(r"\s*#\d+\b")
_STRIP_NOISE_RE = re.compile(r"\s+series\s+chipset\b", re.IGNORECASE)
_CPP_RESERVED = frozenset(
    {
        "alignas", "alignof", "asm", "auto", "bool", "break", "case", "catch",
        "char", "class", "const", "constexpr", "continue", "default", "delete",
        "do", "double", "else", "enum", "explicit", "export", "extern", "false",
        "float", "for", "friend", "goto", "if", "inline", "int", "long",
        "mutable", "namespace", "new", "noexcept", "nullptr", "operator",
        "private", "protected", "public", "register", "return", "short",
        "signed", "sizeof", "static", "struct", "switch", "template", "this",
        "throw", "true", "try", "typedef", "typename", "union", "unsigned",
        "using", "virtual", "void", "volatile", "while",
    }
)
_VENDOR_PREFIXES: tuple[tuple[str, str], ...] = (
    ("advanced micro devices", "amd"),
    ("intel corporation", "intel"),
    ("nvidia corporation", "nvidia"),
    ("realtek semiconductor", "realtek"),
    ("broadcom", "broadcom"),
    ("qualcomm", "qualcomm"),
    ("red hat", "virtio"),
    ("marvell", "marvell"),
    ("mellanox", "mellanox"),
    ("asmedia", "asmedia"),
)
_CLASS_RULES: tuple[tuple[tuple[str, ...], str], ...] = (
    (("host bridge", "pci bridge", "isa bridge", "cardbus bridge"), "bridge"),
    (("vga compatible", "3d controller", "display controller"), "gpu"),
    (("ethernet controller", "network controller", "wi-fi", "wifi"), "net"),
    (("sata controller", "non-volatile memory", "nvme", "raid bus", "sas", "ide interface", "mass storage"), "storage"),
    (("usb controller",), "usb"),
    (("audio device", "multimedia audio", "sound"), "audio"),
    (("smbus", "serial bus controller"), "smbus"),
    (("communication controller",), "comms"),
    (("encryption controller", "crypto"), "crypto"),
    (("input device", "keyboard", "mouse"), "input"),
    (("pic", "apic", "interrupt controller"), "irq"),
)
_KERNEL_TCB_TOKENS = ("vtd", "vt-d", "iommu")
_DEFERRED_PLATFORM_CLASSES = frozenset({"comms"})
_GENERIC_PROTOCOLS: tuple[tuple[str, str, str], ...] = (
    ("xhci", "usb", "xhci"),
    ("enhanced host controller", "usb", "ehci"),
    ("ehci", "usb", "ehci"),
    ("uhci", "usb", "uhci"),
    ("ohci", "usb", "ohci"),
    ("hd audio", "audio", "hda"),
    ("hdmi audio", "audio", "hda"),
    ("nvme", "storage", "nvme"),
)


@dataclass(frozen=True)
class PciEntry:
    """Single parsed record from an lspci text listing."""

    bdf: str
    pci_class: str
    class_hex: str
    description: str
    revision: str
    vendor_id: str
    device_id: str
    triage: str
    category: str
    vendor: str
    device: str


@dataclass(frozen=True)
class GroupedDriver:
    """Deduplicated driver target aggregated across matching PCI functions."""

    triage: str
    category: str
    vendor: str
    device: str
    rel_path: str
    cpp_namespace: str
    cpp_class: str
    req_prefix: str
    status: str
    bdfs: tuple[str, ...]
    pci_ids: tuple[str, ...]
    sample_desc: str


def _sanitise_slug(raw: str) -> str:
    """Convert raw text to a valid lowercase C++23 namespace slug."""
    cleaned = re.sub(r"[^a-z0-9]+", "_", raw.lower()).strip("_")
    cleaned = re.sub(r"_+", "_", cleaned)
    if not cleaned:
        return "device"
    if cleaned[0].isdigit():
        cleaned = f"d_{cleaned}"
    if cleaned in _CPP_RESERVED:
        cleaned = f"{cleaned}_dev"
    return cleaned


def _extract_vendor(desc: str) -> tuple[str, str]:
    """Identify the vendor slug and strip corporate suffixes from description."""
    lower = desc.lower()
    for prefix, slug in _VENDOR_PREFIXES:
        if lower.startswith(prefix):
            rest = desc[len(prefix) :].lstrip(" ,\t")
            rest = re.sub(r"^(?:inc|ltd|corp|corporation|co)\.?\s*", "", rest, flags=re.IGNORECASE)
            rest = re.sub(r"^\[[^\]]+\]\s*", "", rest)
            return slug, rest
    first = desc.split()[0] if desc.split() else "unknown"
    return _sanitise_slug(first), desc


def _classify_entry(pci_class: str, class_hex: str, desc: str) -> tuple[str, str]:
    """Classify an lspci entry into triage category and roadmap category slug."""
    cls_low = pci_class.lower()
    desc_low = desc.lower()
    if "iio ras" in desc_low:
        return "actionable", "ras"
    if any(
        token in desc_low
        for token in (
            "memory controller",
            "target address/thermal/ras",
            "channel target address decoder",
            "ddrio",
            "power control unit",
        )
    ):
        return "actionable", "ras"
    if class_hex.lower() == "ffff":
        return "kernel_tcb", "platform"
    if any(token in desc_low for token in _KERNEL_TCB_TOKENS):
        return "kernel_tcb", "irq"
    for keywords, slug in _CLASS_RULES:
        if any(key in cls_low for key in keywords):
            if slug in {"bridge", "irq"}:
                return "kernel_tcb", slug
            if slug in _DEFERRED_PLATFORM_CLASSES:
                return "platform", slug
            return "actionable", slug
    return "platform", "platform"


def _match_generic_protocol(desc: str, category: str) -> tuple[str, str] | None:
    """Map vendor-neutral class controllers to generic vendor and protocol slugs."""
    low = desc.lower()
    for marker, expected_cat, protocol in _GENERIC_PROTOCOLS:
        if marker in low and category == expected_cat:
            return "generic", protocol
    return None


def _match_intel_chipset_target(vendor: str, normalised: str, category: str) -> str | None:
    """Return canonical Intel chipset device slugs for SMBus, AHCI, and RAS controllers."""
    low = normalised.lower()
    if category == "ras" and vendor == "intel":
        if "iio ras" in low:
            return "xeon_iio_ras"
        if "power control unit" in low:
            return "xeon_pcu_ras"
        if any(k in low for k in ("memory controller", "target address/thermal/ras", "channel target address decoder", "ddrio")):
            return "xeon_imc_edac"
    if category == "smbus" and vendor == "intel" and any(k in low for k in ("c610", "ich", "x99")):
        return "i801"
    chipset_match = _CHIPSET_RE.search(normalised)
    if chipset_match and "ahci" in low:
        return _sanitise_slug(f"{chipset_match.group(1)}_ahci")
    return None


def _derive_device_name(normalised: str, category: str) -> str:
    """Extract a clean device slug from a normalised controller description."""
    bracket_idx = normalised.find("[")
    head = normalised[:bracket_idx].strip() if bracket_idx > 0 else normalised.strip()
    words = [w for w in re.split(r"[^A-Za-z0-9]+", head) if w]
    if category == "gpu" and words:
        return _sanitise_slug(words[0])
    model_match = _MODEL_RE.search(head)
    if model_match:
        return _sanitise_slug(model_match.group(1))
    if words:
        return _sanitise_slug("_".join(words[:2]))
    return _sanitise_slug(f"{category}_device")


def _derive_target(vendor: str, rest: str, category: str) -> tuple[str, str]:
    """Resolve vendor and device slugs following the upstream roadmap layout."""
    generic = _match_generic_protocol(rest, category)
    if generic is not None:
        return generic
    normalised = _STRIP_NOISE_RE.sub("", _INSTANCE_RE.sub("", rest))
    chipset_dev = _match_intel_chipset_target(vendor, normalised, category)
    if chipset_dev is not None:
        return vendor, chipset_dev
    return vendor, _derive_device_name(normalised, category)


def _to_cpp_class(device: str) -> str:
    """Convert a snake_case device slug into a PascalCase driver class name."""
    parts = [p.capitalize() for p in device.split("_") if p]
    return f"{''.join(parts)}Driver"


def _to_req_prefix(device: str) -> str:
    """Build the upstream VICTORIOS-DRV requirement prefix for a device."""
    compact = re.sub(r"[^A-Z0-9]", "", device.upper())
    return f"VICTORIOS-DRV-{compact}"


def parse_lspci_line(line: str) -> PciEntry | None:
    """Parse one lspci line into a PciEntry, or None for blank or non-matching lines."""
    stripped = line.strip()
    if not stripped:
        return None
    match = _LSPCI_LINE_RE.match(stripped)
    if not match:
        return None
    pci_class = match.group("pci_class").strip()
    class_hex = match.group("class_hex") or ""
    desc = match.group("desc").strip()
    id_match = _PCI_IDS_RE.search(desc)
    vendor_id = id_match.group(1).lower() if id_match else ""
    device_id = id_match.group(2).lower() if id_match else ""
    triage, category = _classify_entry(pci_class, class_hex, desc)
    raw_vendor, rest = _extract_vendor(desc)
    vendor, device = _derive_target(raw_vendor, rest, category)
    return PciEntry(
        bdf=match.group("bdf"),
        pci_class=pci_class,
        class_hex=class_hex,
        description=desc,
        revision=match.group("rev") or "",
        vendor_id=vendor_id,
        device_id=device_id,
        triage=triage,
        category=category,
        vendor=vendor,
        device=device,
    )


def _group_entries(
    entries: list[PciEntry],
    workspace_root: pathlib.Path,
) -> list[GroupedDriver]:
    """Deduplicate PCI functions that share the same driver target path."""
    buckets: dict[tuple[str, str, str, str], list[PciEntry]] = {}
    for entry in entries:
        key = (entry.triage, entry.category, entry.vendor, entry.device)
        buckets.setdefault(key, []).append(entry)

    groups: list[GroupedDriver] = []
    for (triage, cat, vendor, device), items in sorted(buckets.items()):
        rel_path = f"userspace/drivers/{cat}/{vendor}/{device}"
        status = "present" if (workspace_root / rel_path).is_dir() else "missing"
        bdfs = tuple(sorted({item.bdf for item in items}))
        pci_ids = tuple(
            sorted({f"{item.vendor_id}:{item.device_id}" for item in items if item.vendor_id})
        )
        groups.append(
            GroupedDriver(
                triage=triage,
                category=cat,
                vendor=vendor,
                device=device,
                rel_path=rel_path,
                cpp_namespace=f"{cat}::{vendor}::{device}",
                cpp_class=_to_cpp_class(device),
                req_prefix=_to_req_prefix(device),
                status=status,
                bdfs=bdfs,
                pci_ids=pci_ids,
                sample_desc=items[0].description,
            )
        )
    return groups


def _filter_groups(
    groups: list[GroupedDriver],
    triage: str,
    category_filter: str | None,
    vendor_filter: str | None,
) -> list[GroupedDriver]:
    """Filter grouped drivers by triage category, driver category, and vendor slug."""
    result: list[GroupedDriver] = []
    for group in groups:
        if triage != "all" and group.triage != triage:
            continue
        if category_filter and group.category != category_filter.lower():
            continue
        if vendor_filter and group.vendor != vendor_filter.lower():
            continue
        result.append(group)
    return result


def _render_table(groups: list[GroupedDriver]) -> str:
    """Format grouped drivers as a compact aligned text table."""
    if not groups:
        return "No matching PCI entries found."
    header = (
        f"{'TRIAGE':<10} {'STATUS':<7} {'PATH':<44} "
        f"{'CLASS':<18} {'REQ PREFIX':<26} {'BDFS'}"
    )
    sep = "-" * len(header)
    lines = [header, sep]
    for grp in groups:
        bdfs = ",".join(grp.bdfs)
        lines.append(
            f"{grp.triage:<10} {grp.status:<7} {grp.rel_path:<44} "
            f"{grp.cpp_class:<18} {grp.req_prefix:<26} {bdfs}"
        )
    return "\n".join(lines)


def _render_json(groups: list[GroupedDriver]) -> str:
    """Format grouped drivers as indented JSON."""
    payload = [
        {
            "triage": grp.triage,
            "status": grp.status,
            "category": grp.category,
            "vendor": grp.vendor,
            "device": grp.device,
            "rel_path": grp.rel_path,
            "cpp_namespace": grp.cpp_namespace,
            "cpp_class": grp.cpp_class,
            "req_prefix": grp.req_prefix,
            "bdfs": list(grp.bdfs),
            "pci_ids": list(grp.pci_ids),
            "sample_desc": grp.sample_desc,
        }
        for grp in groups
    ]
    return json.dumps(payload, indent=2)


def _build_parser() -> argparse.ArgumentParser:
    """Create the command-line argument parser."""
    parser = argparse.ArgumentParser(
        description=(
            "Parse lspci output and suggest userspace/drivers/<category>/<vendor>/<device>/ targets."
        )
    )
    parser.add_argument(
        "lspci_path",
        nargs="?",
        default="lspci.log",
        help="Path to the lspci text file (default: lspci.log).",
    )
    parser.add_argument(
        "--workspace-root",
        default=".",
        help="Repository root used to detect existing driver directories.",
    )
    parser.add_argument(
        "--triage",
        choices=("actionable", "platform", "kernel_tcb", "all"),
        default="actionable",
        help="Triage filter to display (default: actionable).",
    )
    parser.add_argument("--category-filter", default=None, help="Filter by driver category slug.")
    parser.add_argument("--vendor-filter", default=None, help="Filter by vendor slug.")
    parser.add_argument(
        "--format",
        choices=("table", "json"),
        default="table",
        help="Output format (default: table).",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    """Run the lspci parser and emit driver scaffolding candidates."""
    args = _build_parser().parse_args(argv)
    log_path = pathlib.Path(args.lspci_path)
    if not log_path.is_file():
        print(f"[FAIL] lspci log not found: {log_path}", file=sys.stderr)
        return 1

    entries: list[PciEntry] = []
    for raw_line in log_path.read_text(encoding="utf-8").splitlines():
        parsed = parse_lspci_line(raw_line)
        if parsed is not None:
            entries.append(parsed)

    groups = _group_entries(entries, pathlib.Path(args.workspace_root))
    selected = _filter_groups(groups, args.triage, args.category_filter, args.vendor_filter)
    output = _render_json(selected) if args.format == "json" else _render_table(selected)
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
