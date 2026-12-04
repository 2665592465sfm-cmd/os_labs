#include <defs.h>
#include <elf.h>
#include <error.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

static volatile int shared_data = 7;
static int wait_status __attribute__((aligned(4096))) = -1;
static const uint32_t read_only = 0x12345678;

static const struct {
    struct elfhdr elf;
    struct proghdr program;
    uint32_t instructions[4];
} image = {
    .elf = {
        .e_magic = ELF_MAGIC, .e_elf = {2, 1, 1}, .e_type = 2,
        .e_machine = 243, .e_version = 1, .e_entry = 0x400000,
        .e_phoff = sizeof(struct elfhdr), .e_ehsize = sizeof(struct elfhdr),
        .e_phentsize = sizeof(struct proghdr), .e_phnum = 1,
    },
    .program = {
        .p_type = ELF_PT_LOAD, .p_flags = ELF_PF_R | ELF_PF_X,
        .p_offset = sizeof(struct elfhdr) + sizeof(struct proghdr),
        .p_va = 0x400000, .p_filesz = 16, .p_memsz = 16, .p_align = 1,
    },
    // li a0, SYS_exit; li a1, 91; ecall; j .
    .instructions = {0x00100513, 0x05b00593, 0x00000073, 0x0000006f},
};

int main(void)
{
    int parent = getpid();
    unsigned char malformed[sizeof(image)] = {0};
    assert(exec("edge", malformed, sizeof(malformed)) == -E_INVAL_ELF);
    assert(getpid() == parent);
    cprintf("PASS failed exec preserves old image\n");

    int child = fork();
    assert(child >= 0);
    if (child == 0) {
        assert(shared_data == 7 && wait_status == -1);
        shared_data = 19;
        assert(shared_data == 19);
        exec("edge", &image, sizeof(image));
        panic("valid exec returned");
    }
    assert(waitpid(child, (int *)1) == -E_INVAL);
    assert(waitpid(child, &wait_status) == 0 && wait_status == 91);
    assert(waitpid(child, &wait_status) == -E_BAD_PROC);
    assert(shared_data == 7);
    shared_data = 23;
    assert(shared_data == 23);
    cprintf("PASS private fork and wait after invalid pointer\n");
    cprintf("PASS exec replacement exits with status 91\n");

    child = fork();
    assert(child >= 0);
    if (child == 0) {
        struct elfhdr invalid_entry = image.elf;
        invalid_entry.e_phnum = 0;
        exec("edge", &invalid_entry, sizeof(invalid_entry));
        panic("failed replacement returned after discarding the old image");
    }
    assert(waitpid(child, &wait_status) == 0 && wait_status == -E_INVAL_ELF);
    cprintf("PASS failed load after old image release exits cleanly\n");

    child = fork();
    assert(child >= 0);
    if (child == 0) {
        // A genuinely read-only ELF page must never become writable via COW.
        asm volatile("sw zero, 0(%0)" : : "r"(&read_only) : "memory");
        panic("write to a read-only page succeeded");
    }
    assert(waitpid(child, &wait_status) == 0 && wait_status == -E_KILLED);
    assert(*(const volatile uint32_t *)&read_only == 0x12345678);
    cprintf("PASS genuine read-only mapping stays read-only after fork\n");

    child = fork();
    assert(child >= 0);
    if (child == 0) {
        int grandchild = fork();
        assert(grandchild >= 0);
        if (grandchild == 0) {
            yield();
            cprintf("PASS orphan ran after original parent exit\n");
            exit(9);
        }
        exit(5);
    }
    assert(waitpid(child, &wait_status) == 0 && wait_status == 5);
    return 0;
}
