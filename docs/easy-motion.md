# Native Copy-Mode EasyMotion

Built-in, zero-latency EasyMotion jumping implemented directly in tmux's copy-mode grid (`window-copy-em.c`).

## Highlights

- **Immune to continuously scrolling output**: scans copy-mode's frozen backing grid directly (no external processes, FIFOs, or swap panes).
- **Native cell geometry**: accurate positioning and overlay rendering for CJK wide characters, emoji, tabs, line numbers, horizontal panning, and active visual selections.
- **Full motion set**: `w/W/b/B/e/E/ge/gE`, `j/J/k/K`, `f/F/t/T/f2/F2`, `bd-*`, `c` (CamelCase/`snake_case`), multi-level label grouping, and optional incremental smartcase `flash` search.
- **Upstream-identical defaults**: disabled (`easy-motion-preset off`) unless explicitly configured.

## Quick Configuration

Enable the `space` preset in `~/.tmux.conf`:

```tmux
set -sq easy-motion-preset space
set -gqw copy-mode-easy-motion-keys "asdghklqwertyuiopzxcvbnmfj"
```

- `prefix + Space`: enters copy-mode (if needed) and opens the motion selector (`copy-mode -E`); `Esc` returns to normal mode if copy-mode was entered by this command.
- `Space` in `copy-mode-vi` (or `M-Space` in `copy-mode`): opens the motion selector in-place (`send-keys -X easy-motion`).
- Inside the motion selector: `w/W/b/B/e/E/ge/gE/j/J/k/K/f/F/t/T/s(bd-f)/S(bd-f2)/c` (and `/` for incremental `flash`).

Or keep `easy-motion-preset off` and bind any key directly (no `switch-client` tables required):

```tmux
bind-key ; copy-mode -E
bind-key -T copy-mode-vi ; send-keys -X easy-motion
```

## Options & Formats

- Server option: `easy-motion-preset` (`off` | `space` | `flash`, default `off`)
- Window options:
  - `copy-mode-easy-motion-keys`
  - `copy-mode-easy-motion-dim-style`
  - `copy-mode-easy-motion-style`
  - `copy-mode-easy-motion-first-style`
  - `copy-mode-easy-motion-second-style`
  - `copy-mode-easy-motion-match-style`
- Format variables: `#{copy_easy_motion}`, `#{copy_easy_motion_targets}`
