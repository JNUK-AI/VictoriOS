"""Two-tier dataset generation and offline qualification tools for Bosun."""

from .assemble_and_train import (
    MODEL_SIZE_LIMITS_BYTES,
    export_qlora_gguf,
    mix_dataset_shards,
    run_offline_qualification,
    write_dataset_manifest,
)
from .extract_tier_a import (
    build_anti_linux_refusals,
    extract_quorum_facts,
    extract_tier_a,
    extract_xcu_contracts,
)
from .oracle_filter import (
    check_schema_turn,
    check_xcu_syntax,
    check_z3_turn,
    filter_dialogue_shard,
)
from .synthesise_tier_b import (
    hash_source_artefact,
    load_cached_shard,
    query_herald_teacher,
    synthesise_tier_b,
)

__all__ = [
    "MODEL_SIZE_LIMITS_BYTES",
    "build_anti_linux_refusals",
    "check_schema_turn",
    "check_xcu_syntax",
    "check_z3_turn",
    "export_qlora_gguf",
    "extract_quorum_facts",
    "extract_tier_a",
    "extract_xcu_contracts",
    "filter_dialogue_shard",
    "hash_source_artefact",
    "load_cached_shard",
    "mix_dataset_shards",
    "query_herald_teacher",
    "run_offline_qualification",
    "synthesise_tier_b",
    "write_dataset_manifest",
]
