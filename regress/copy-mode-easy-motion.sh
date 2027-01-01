#!/bin/sh

. ./regress-common.inc

PATH=/bin:/usr/bin
TERM=screen
LC_ALL=C.UTF-8
EDITOR=
VISUAL=
export PATH TERM LC_ALL EDITOR VISUAL

[ -z "$TEST_TMUX" ] && TEST_TMUX=$(readlink -f ../tmux)
TMUX="$TEST_TMUX -LtestEM$$ -f/dev/null"
OUT="$TEST_TMUX -LtestEMOut$$ -f/dev/null"

fail()
{
	echo "FAIL: $*" >&2
	exit 1
}

cleanup()
{
	stop_server $OUT 2>/dev/null || true
	stop_server $TMUX 2>/dev/null || true
}
trap cleanup 0
trap 'exit 1' 1 2 3 15

assert_eq()
{
	actual="$1"
	expected="$2"
	msg="$3"
	if [ "$actual" != "$expected" ]; then
		fail "$msg: expected [$expected], got [$actual]"
	fi
}

check_xy()
{
	wait_for_output "$1,$2" $TMUX display-message -p \
	    '#{copy_cursor_x},#{copy_cursor_y}' ||
		fail "cursor did not reach ($1,$2); got $($TMUX display-message -p '#{copy_cursor_x},#{copy_cursor_y}')"
}

reset_cursor_top_left()
{
	$TMUX send-keys -X history-top || exit 1
	$TMUX send-keys -X start-of-line || exit 1
}

# Start server with a rich fixture covering ASCII, punctuation, CamelCase,
# snake_case, CJK, emoji, tabs, and prompt-like lines.
$TMUX new-session -d -x80 -y12 \
	"printf 'alpha beta gamma delta\nfooBar_bazQux one-two\n中文 alpha 😀 beta\n\tindented\tafter\nAlpha alphaBeta aaaa\n❯ prompt\n'; exec sleep 120" || exit 1
$TMUX set-option -g window-size manual || exit 1
$TMUX set-window-option -g mode-keys vi || exit 1
wait_for_text "prompt" $TMUX capture-pane -p || exit 1

# Attach a real client via outer tmux to exercise server-client.c key routing.
$OUT new-session -d -x80 -y13 "exec $TMUX attach" || exit 1
wait_for_clients 1 $TMUX || exit 1

# 1. Verify default state is 100% upstream-identical (preset=off).
assert_eq "$($TMUX show-options -gqv copy-mode-easy-motion-keys)" \
	"asdghklqwertyuiopzxcvbnmfj;" "default keys option"
assert_eq "$($TMUX show-options -sv easy-motion-preset)" \
	"off" "default preset must be off"
$TMUX list-keys -T prefix Space | grep -q 'next-layout' ||
	fail "default prefix Space must remain next-layout"
$TMUX list-keys -T copy-mode-vi Space | grep -q 'begin-selection' ||
	fail "default copy-mode-vi Space must remain begin-selection"
if $TMUX list-keys -T copy-mode-vi | grep -q ' s '; then
	fail "s should not be bound by default in copy-mode-vi"
fi
if $TMUX list-keys -T easy-motion >/dev/null 2>&1; then
	fail "no extra easy-motion key table should exist by default"
fi

# 1b. Verify easy-motion-preset space / off / user-override preservation / copy-mode -E.
$TMUX set-option -s easy-motion-preset space || exit 1
$TMUX list-keys -T prefix Space | grep -q 'copy-mode -E' ||
	fail "space preset did not bind prefix Space to copy-mode -E"
$TMUX list-keys -T copy-mode-vi Space | grep -q 'easy-motion' ||
	fail "space preset did not bind copy-mode-vi Space"

# copy-mode -E from normal mode -> Escape returns cleanly to normal mode.
$TMUX copy-mode -E || exit 1
assert_eq "$($TMUX display-message -p '#{pane_in_mode}')" "1" "copy-mode -E entered copy-mode"
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "copy-mode -E activated menu"
$TMUX send-keys -K Escape || exit 1
wait_for_output "0" $TMUX display-message -p '#{pane_in_mode}' ||
	fail "Escape from normal-mode copy-mode -E did not exit copy-mode"

# copy-mode -E from normal mode -> menu key 's' (bd-f) -> 'Q' jumps to (10,1)!
$TMUX copy-mode -E || exit 1
$TMUX send-keys -K s Q || exit 1
check_xy 10 1
assert_eq "$($TMUX display-message -p '#{pane_in_mode}')" "1" "jump kept copy-mode active"

# Menu inside copy-mode: Space -> g e (ge) from (11,0) -> 's' lands on alpha end (4,0).
reset_cursor_top_left
$TMUX send-keys -N11 -X cursor-right || exit 1
$TMUX send-keys -K Space g e s || exit 1
check_xy 4 0

# Menu inside copy-mode -> Escape stays in copy-mode.
$TMUX send-keys -K Space Escape || exit 1
assert_eq "$($TMUX display-message -p '#{pane_in_mode}')" "1" "copy-mode Escape stayed in copy-mode"
$TMUX send-keys -X cancel || exit 1

# User override after preset must survive turning preset off; untouched keys restore.
$TMUX bind-key -T prefix Space display-message "custom" || exit 1
$TMUX set-option -s easy-motion-preset off || exit 1
$TMUX list-keys -T prefix Space | grep -q 'custom' ||
	fail "disabling preset clobbered user-overridden prefix Space"
$TMUX list-keys -T copy-mode-vi Space | grep -q 'begin-selection' ||
	fail "disabling preset did not restore copy-mode-vi Space"
$TMUX bind-key -T prefix Space next-layout || exit 1

# Verify flash preset binds and cleanly resets to off.
$TMUX set-option -s easy-motion-preset flash || exit 1
$TMUX list-keys -T copy-mode-vi s | grep -q 'easy-motion flash' ||
	fail "flash preset did not bind copy-mode-vi s"
$TMUX set-option -s easy-motion-preset off || exit 1
if $TMUX list-keys -T copy-mode-vi | grep -q ' s '; then
	fail "disabling flash preset did not unbind copy-mode-vi s"
fi

# 2. Classic motions: w, b, e, ge, W, B, E, gE, j, J, k, K, c, bd-*.
$TMUX copy-mode || exit 1
reset_cursor_top_left

# w from (0,0) on "alpha beta gamma delta": targets beta(6), gamma(11), delta(17)...
$TMUX send-keys -X easy-motion w || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "em active for w"
$TMUX send-keys -K a || exit 1
check_xy 6 0
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "em cleared after jump"

# b from (17,0) ("delta"): backward targets gamma(11)='a', beta(6)='s', alpha(0)='d'
$TMUX send-keys -X start-of-line || exit 1
$TMUX send-keys -N17 -X cursor-right || exit 1
$TMUX send-keys -X easy-motion b || exit 1
$TMUX send-keys -K s || exit 1
check_xy 6 0

# e from (0,0): word ends alpha(4)='a', beta(9)='s', ...
reset_cursor_top_left
$TMUX send-keys -X easy-motion e || exit 1
$TMUX send-keys -K a || exit 1
check_xy 4 0

# ge from (11,0) ("gamma"): backward word ends beta(9)='a', alpha(4)='s'
reset_cursor_top_left
$TMUX send-keys -N11 -X cursor-right || exit 1
$TMUX send-keys -X easy-motion ge || exit 1
$TMUX send-keys -K s || exit 1
check_xy 4 0

# W vs w on "fooBar_bazQux one-two" (row 1):
# W from (0,1): next WORD is one-two(14), NOT two(18).
reset_cursor_top_left
$TMUX send-keys -X cursor-down || exit 1
$TMUX send-keys -X easy-motion W || exit 1
$TMUX send-keys -K a || exit 1
check_xy 14 1

# E from (14,1) ("one-two"): end of WORD is 'o' at col 20
$TMUX send-keys -X easy-motion E || exit 1
$TMUX send-keys -K a || exit 1
check_xy 20 1

# c (CamelCase / snake_case) on row 1 "fooBar_bazQux":
# from (0,1), targets B(3), b(7), Q(10)
reset_cursor_top_left
$TMUX send-keys -X cursor-down || exit 1
$TMUX send-keys -X easy-motion c || exit 1
$TMUX send-keys -K s || exit 1
check_xy 7 1

# j (first non-blank below) from row 0: row 1(0)='a', row 2(0)='s', row 3(8)='d' (after tab!)
reset_cursor_top_left
$TMUX send-keys -X easy-motion j || exit 1
$TMUX send-keys -K d || exit 1
check_xy 8 3

# k (first non-blank above) from row 5 ("❯ prompt"): row 4(0)='a', row 3(8)='s'
reset_cursor_top_left
$TMUX send-keys -N5 -X cursor-down || exit 1
$TMUX send-keys -X easy-motion k || exit 1
$TMUX send-keys -K s || exit 1
check_xy 8 3

# J (last non-blank below) from row 0: row 1 ends at 'o' (col 20)
reset_cursor_top_left
$TMUX send-keys -X easy-motion J || exit 1
$TMUX send-keys -K a || exit 1
check_xy 20 1

# 3. Single-target auto-jump & zero-target handling (with and without -q).
reset_cursor_top_left
$TMUX send-keys -X easy-motion f Q || exit 1
check_xy 10 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "single-target auto-jumped"

# Zero targets keeps cursor and stays in copy-mode without -q.
$TMUX send-keys -X easy-motion f Z || exit 1
check_xy 10 1
assert_eq "$($TMUX display-message -p '#{pane_in_mode}')" "1" "zero-target stayed in copy-mode"

# Zero targets with -q exits copy-mode.
$TMUX send-keys -X easy-motion -q f Z || exit 1
wait_for_output "0" $TMUX display-message -p '#{pane_in_mode}' ||
	fail "-q did not exit copy-mode on zero targets"

# 4. Inline argument input for f / bd-f2 (without pre-passed arg) + overlapping f2.
$TMUX copy-mode || exit 1
reset_cursor_top_left
$TMUX send-keys -N4 -X cursor-down || exit 1
# Row 4 is "Alpha alphaBeta aaaa". Start at col 15 (space before "aaaa").
$TMUX send-keys -N15 -X cursor-right || exit 1
$TMUX send-keys -X easy-motion f2 || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "em active waiting for f2"
# Type "aa" inline -> overlapping matches at col 16, 17, 18 (3 targets!)
$TMUX send-keys -K a || exit 1
$TMUX send-keys -K a || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion_targets}')" "3" "overlapping aa matches"
# Pick 2nd match ('s') -> col 17
$TMUX send-keys -K s || exit 1
check_xy 17 4

# 5. Unicode: CJK wide char, width-2 emoji, t / T around wide chars.
# Row 2: "中文 alpha 😀 beta"
# cols: 中(0..1) 文(2..3) ' '(4) alpha(5..9) ' '(10) 😀(11..12) ' '(13) beta(14..17)
reset_cursor_top_left
$TMUX send-keys -N2 -X cursor-down || exit 1
# Jump directly onto width-2 emoji '😀' via f
$TMUX send-keys -X easy-motion f '😀' || exit 1
check_xy 11 2

# Jump before '文' (col 2) via t from row 1 -> lands on '中' (col 0)!
reset_cursor_top_left
$TMUX send-keys -X cursor-down || exit 1
$TMUX send-keys -X easy-motion t '文' || exit 1
check_xy 0 2

# T '😀' from row 3 -> lands on space right after width-2 emoji (col 13)!
reset_cursor_top_left
$TMUX send-keys -N3 -X cursor-down || exit 1
$TMUX send-keys -X easy-motion T '😀' || exit 1
check_xy 13 2

# 6. Multi-level grouping with 2-key alphabet + Backspace undo + Escape cancel.
$TMUX set-window-option copy-mode-easy-motion-keys "as" || exit 1
reset_cursor_top_left
$TMUX send-keys -X easy-motion w || exit 1
total_targets=$($TMUX display-message -p '#{copy_easy_motion_targets}')
[ "$total_targets" -gt 4 ] || fail "expected >4 word targets, got $total_targets"
# Press 's' to descend into grouped slot, then BSpace to undo back to full set.
$TMUX send-keys -K s || exit 1
narrow_targets=$($TMUX display-message -p '#{copy_easy_motion_targets}')
[ "$narrow_targets" -lt "$total_targets" ] ||
	fail "descending group did not narrow targets ($narrow_targets vs $total_targets)"
$TMUX send-keys -K BSpace || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion_targets}')" "$total_targets" \
	"BSpace did not restore full target count"
# Cancel with Escape leaves cursor at (0,0).
$TMUX send-keys -K Escape || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "Escape did not exit em"
check_xy 0 0
$TMUX set-window-option -u copy-mode-easy-motion-keys || exit 1

# 7. Flash incremental mode (explicitly invoked via easy-motion flash):
#    smartcase, conflict-free labels, BSpace query editing, Enter jump.
reset_cursor_top_left
$TMUX send-keys -X easy-motion flash || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "explicit flash activated"
# Type "alph" (lowercase -> smartcase matches "alpha" on row 2, "Alpha" and "alphaBeta" on row 4;
# note row 0 col 0 is cursor position so skipped).
$TMUX send-keys -K a l p h || exit 1
flash_count=$($TMUX display-message -p '#{copy_easy_motion_targets}')
assert_eq "$flash_count" "3" "smartcase flash match count for 'alph'"
# 'a' follows "alph" in all 3 matches, so pressing 'a' must EXTEND query to "alpha", NOT jump!
$TMUX send-keys -K a || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" \
	"conflicting next-char 'a' should narrow flash query, not jump"
assert_eq "$($TMUX display-message -p '#{copy_easy_motion_targets}')" "3" \
	"query 'alpha' still matches 3 places"
# Now type 'B' (uppercase -> case-sensitive? "alphaB" uniquely matches "alphaBeta" at (6,4)!)
$TMUX send-keys -K B || exit 1
check_xy 6 4
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "unique flash auto-jumped"

# Test flash BSpace after typo + Enter to jump to closest match.
# "de" matches "delta"(17,0) and "indented"(10,3); adding 'z' -> 0 matches;
# BSpace recovers the 2 matches; Enter jumps to closest match "delta"(17,0).
reset_cursor_top_left
$TMUX send-keys -X easy-motion flash || exit 1
$TMUX send-keys -K d e z || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion_targets}')" "0" "typo gives 0 matches"
$TMUX send-keys -K BSpace || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion_targets}')" "2" "BSpace recovered matches"
$TMUX send-keys -K Enter || exit 1
check_xy 17 0

# 8. Visual selection preservation & -s auto-begin-selection.
reset_cursor_top_left
$TMUX send-keys -X begin-selection || exit 1
$TMUX send-keys -X easy-motion f g || exit 1
# From (0,0) to 'g' of "gamma" at (11,0) -> selects "alpha beta g"
$TMUX send-keys -X copy-selection -C || exit 1
assert_eq "$($TMUX show-buffer)" "alpha beta g" "visual selection extended by easy-motion"

# Test -s auto-begin-selection when no selection is active.
reset_cursor_top_left
$TMUX send-keys -X easy-motion -s f g || exit 1
check_xy 11 0
assert_eq "$($TMUX display-message -p '#{selection_present}')" "1" "-s started selection"
$TMUX send-keys -X clear-selection || exit 1

# 9. Line numbers compatibility + resize safety.
$TMUX set-window-option copy-mode-line-numbers absolute || exit 1
reset_cursor_top_left
$TMUX send-keys -X easy-motion f d || exit 1
$TMUX send-keys -K a || exit 1
check_xy 17 0

$TMUX send-keys -X easy-motion w || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "em active before resize"
$TMUX resize-window -x60 -y10 || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "resize cleared em cleanly"
$TMUX set-window-option -u copy-mode-line-numbers || exit 1

# 10. Continuous high-frequency scrolling output!
#     Create a second window streaming lines every 15ms continuously.
$TMUX new-window -n stream \
	'i=1; while true; do printf "line %04d alpha target_%04d omega\n" "$i" "$i"; i=$((i + 1)); sleep 0.015; done' || exit 1
wait_for_text "line 0025" $TMUX capture-pane -p || exit 1

# 10a. Atomic normal -> copy-mode + easy-motion while streaming fast.
$TMUX copy-mode \; send-keys -X easy-motion b || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "1" "streaming normal->em active"
# Let the background process emit ~20 more lines while labels are displayed!
sleep 0.35
assert_eq "$($TMUX display-message -p '#{pane_unseen_changes}')" "1" \
	"background pane should have unseen output while em is open"
# Pick first backward word ('a' = "omega" on the last non-empty frozen line)
$TMUX send-keys -K a || exit 1
assert_eq "$($TMUX display-message -p '#{copy_easy_motion}')" "0" "streaming jump completed"
word=$($TMUX display-message -p '#{copy_cursor_word}')
assert_eq "$word" "omega" "streaming normal->copy jump landed on exact frozen word"

# 10b. Already in copy-mode (scrolled up into history!) while live pane keeps
#      flooding new lines; perform TWO consecutive easy-motion jumps!
$TMUX send-keys -X -N 5 scroll-up || exit 1
sleep 0.35
assert_eq "$($TMUX display-message -p '#{pane_unseen_changes}')" "1" \
	"unseen changes while scrolled in copy-mode"
frozen_line_before=$($TMUX display-message -p '#{copy_cursor_line}')
# Jump backward to "target_XXXX" on the same frozen line using 'b' ('a' is target_XXXX).
$TMUX send-keys -X easy-motion b || exit 1
sleep 0.2
$TMUX send-keys -K a || exit 1
frozen_line_after=$($TMUX display-message -p '#{copy_cursor_line}')
assert_eq "$frozen_line_after" "$frozen_line_before" \
	"copy-mode scrolled jump stayed on exact frozen line"
word=$($TMUX display-message -p '#{copy_cursor_word}')
case "$word" in
	target_*) ;;
	*) fail "expected cursor on target_XXXX, got [$word] on [$frozen_line_after]" ;;
esac

# Second consecutive jump on the same frozen copy-mode viewport while streaming:
$TMUX send-keys -X easy-motion b || exit 1
$TMUX send-keys -K a || exit 1
word=$($TMUX display-message -p '#{copy_cursor_word}')
assert_eq "$word" "alpha" "second consecutive streaming copy-mode jump landed on alpha"

# 10c. Auto-refresh (refresh-on) pauses while easy-motion is active!
$TMUX send-keys -X history-bottom || exit 1
$TMUX send-keys -X refresh-on || exit 1
sleep 0.15
$TMUX send-keys -X easy-motion b || exit 1
sleep 0.25
$TMUX send-keys -K a || exit 1
word=$($TMUX display-message -p '#{copy_cursor_word}')
assert_eq "$word" "omega" "refresh-on paused cleanly during easy-motion"

echo "ALL NATIVE EASY-MOTION TESTS PASSED"
exit 0
