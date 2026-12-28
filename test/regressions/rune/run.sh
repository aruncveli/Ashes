#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! -f "$1/Cargo.toml" ]]; then
    echo "Usage: bash $0 /path/to/patched-rune" >&2
    exit 2
fi

manifest="$(cd "$1" && pwd)/Cargo.toml"
cd "$(dirname "$manifest")"
gpu_tests=(
    samplerless_integer_fetch_survives_previous_linear_sampler
    separate_nearest_sampler_controls_texture_filtering
    recreated_vertex_buffer_uses_its_own_allocation_offset
    vulkan_exports_clear_written_texture_readback
    clear_one_array_layer_preserves_other_layers
    clear_remaining_mips_and_layers_preserves_other_subresources
)
render_tests=(
    partial_damage_matches_full_redraw_across_updates
    gpu_fills_without_t2t_copy_preserve_settled_glyphs_across_rest_and_page_growth
    gpu_fills_with_t2t_copy_preserve_settled_glyphs_across_rest_and_page_growth
    gpu_glyphs_survive_repeated_full_frame_scene_changes
    compact_glyphs_survive_repeated_mixed_scene_changes
    successive_partial_instance_updates_preserve_other_rectangles
    in_flight_instance_updates_preserve_each_frame
)

run_tests() {
    local package=$1
    shift
    local listing name
    listing=$(cargo test --manifest-path "$manifest" -p "$package" --lib -- --list)
    for name in "$@"; do
        if ! grep -Eq "(^|::)${name}: test$" <<<"$listing"; then
            echo "Missing test in $package: $name" >&2
            exit 1
        fi
        cargo test --manifest-path "$manifest" -p "$package" --lib "$name" -- \
            --test-threads=1 --nocapture
    done
}

run_tests rune-gpu "${gpu_tests[@]}"
run_tests rune-render-core "${render_tests[@]}"
