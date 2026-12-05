"""harness.stage_files(..., absent=...) and harness.fs_absent_flag: the Python half of a name DECLARED ABSENT.

os.h's os_fs_absent reads the flag at OS_FS_OFF_ABSENT; these pin that the harness writes it there, for exactly
the names declared, and that fs_absent_flag names the address a case's scheduled store (a disk swap) must hit.
"""
import pytest

from kit_smoke_project import bind

harness = bind()
import emu            # noqa: E402  (importable once a project is bound)

FILES = [("PRESENT.DAT", b"abcd"), ("GONE.DAT", b"efgh", 16)]


def _entry(pokes, slot):
    return pokes[emu.OS_FS_TABLE + slot * harness.OS_FS_ENTRY]


def _flag(entry):
    return int.from_bytes(entry[harness.OS_FS_OFF_ABSENT:harness.OS_FS_OFF_ABSENT + 4], "big")


def test_only_the_declared_names_are_staged_absent():
    pokes, handles = harness.stage_files(FILES, absent=["GONE.DAT"])
    assert [_flag(_entry(pokes, slot)) for slot in range(2)] == [0, 1]
    assert len(_entry(pokes, 0)) == harness.OS_FS_ENTRY
    assert handles == {"PRESENT.DAT": harness.OS_FS_FIRST_HANDLE, "GONE.DAT": harness.OS_FS_FIRST_HANDLE + 1}


def test_no_absent_names_by_default():
    pokes, _ = harness.stage_files(FILES)
    assert [_flag(_entry(pokes, slot)) for slot in range(2)] == [0, 0]


def test_the_flag_address_is_the_entrys_absent_field():
    _, handles = harness.stage_files(FILES, absent=["GONE.DAT"])
    assert harness.fs_absent_flag(handles["GONE.DAT"]) == (emu.OS_FS_TABLE + harness.OS_FS_ENTRY
                                                          + harness.OS_FS_OFF_ABSENT)


@pytest.mark.parametrize("absent", (["NOT.STAGED"], "GONE.DAT"))
def test_an_absent_name_not_staged_or_a_bare_string_is_refused(absent):
    with pytest.raises(AssertionError):
        harness.stage_files(FILES, absent=absent)


def test_a_handle_past_the_table_has_no_flag():
    with pytest.raises(AssertionError):
        harness.fs_absent_flag(harness.OS_FS_FIRST_HANDLE + harness.OS_FS_SLOTS)
