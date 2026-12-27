# AyuGram / exteraGram supporter arrows

Enable **AyuGram / exteraGram supporter badges** in MawGram settings (the
section containing the MargyGram settings; also searchable by AyuGram).
This option is off by default because enabling it makes a periodic request
to an external service.

The arrow recognizes IDs from the public AyuGram Desktop compact supporter
list, with the original exteraGram compact API as a fallback. It does not
grant Telegram verification, Premium features, MawGram donation rewards,
plugin trust, or any other privileges. User and channel identities are
matched separately, never by display name. Existing MawGram badges and the
current MargyGram/OtherGram badge priority are unchanged. The arrow uses
the existing secondary client-badge slot in chat lists, sender names and
profile headers; overlapping secondary badges follow the existing priority.

The app makes a fixed HTTPS GET at enable-time, then hourly. The request
does not include the logged-in user, viewed peer, credentials or cookies.
Only the two supporter ID lists are consumed; no data is saved to disk.
A malformed response or transport error does not clear a valid list; a valid
empty snapshot does. Disabling the feature cancels the request and clears
the in-memory list. The arrow is a native, theme-colored vector, not an
emoji or a network-loaded image.

API format and icon reference: [AyuGram Desktop RCManager](https://github.com/AyuGram/AyuGramDesktop/blob/b4ae06c3e4b9831027c863e5dbb0a70fe8b66404/Telegram/SourceFiles/ayu/utils/rc_manager.cpp)
and [AyuGram Desktop icon styles](https://github.com/AyuGram/AyuGramDesktop/blob/b4ae06c3e4b9831027c863e5dbb0a70fe8b66404/Telegram/SourceFiles/ayu/ui/ayu_icons.style).
Credit to AyuGram/exteraGram maintainers for the supporter-badge convention
and public compact data contract.

## Focused test

With Qt 6 development libraries installed, from the repository root:

```sh
c++ -std=c++20 -fPIC -ITelegram/SourceFiles tests/test_external_supporter_badges.cpp \
  $(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Network) -o /tmp/supporter-test
/tmp/supporter-test
```

This tests the actual JSON parser, request state machine with fake replies,
and vector rendering at several sizes in light and dark colors.
For a full client check, enable the option and open a known supporter
profile, a normal profile, chat list and group messages in both themes.
Check that existing MawGram/Telegram badges remain present, and that
disabling the option removes the arrow without a restart.
