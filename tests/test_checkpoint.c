#include <assert.h>
#include <stddef.h>

#include "cpu_state.h"

static Uop
uop_with_id(uint64_t id)
{
    Uop uop = uop_empty();
    uop.valid = true;
    uop.id = id;
    return uop;
}

int
main(int argc, char **argv)
{
    assert(argc == 2);
    CPU *cpu = cpu_init(argv[1]);
    assert(cpu != NULL);
    CPUState *s = &cpu->current;

    // #1 writes R1 -> P0, #2 is the branch
    int p0 = freelist_alloc(&s->uprf_free);
    s->front_map[1] = (RegisterMapping){ .valid = true, .physical = p0 };
    for (int i = 0; i < 6; ++i)
    {
        freelist_alloc(&s->ucprf_free);
    }
    int cp = state_checkpoint_save(s, 2);
    assert(cp == 0 && s->checkpoint[cp].valid && s->checkpoint[cp].owner_id == 2);
    assert(state_checkpoint_save(s, 3) == 1);

    // wrong path: #3 writes R1 -> P1, CC list wraps all the way around
    int p1 = freelist_alloc(&s->uprf_free);
    s->front_map[1] = (RegisterMapping){ .valid = true, .physical = p1 };
    for (int i = 0; i < 6; ++i)
    {
        freelist_free(&s->ucprf_free, i);
    }
    for (int i = 0; i < UCPRF_SIZE; ++i)
    {
        freelist_alloc(&s->ucprf_free);
    }
    assert(s->ucprf_free.count == 0);

    for (uint64_t id = 1; id <= 4; ++id)
    {
        s->rob.entry[id - 1] = (ROBEntry){ .valid = true, .id = id };
    }
    s->rob.tail = s->rob.count = 4;
    s->lsq.entry[0] = (LsqEntry){ .valid = true, .id = 1 };
    s->lsq.entry[1] = (LsqEntry){ .valid = true, .id = 3 };
    s->lsq.tail = s->lsq.count = 2;
    s->rs[FU_INT][0] = uop_with_id(1);
    s->rs[FU_INT][1] = uop_with_id(3);
    s->fu_int = uop_with_id(4);
    s->dispatch = uop_with_id(5);
    s->bus[BUS_INT] = (Bus){ .valid = true, .id = 3 };

    state_flush_after(s, 2);
    state_checkpoint_restore(s, cp);

    assert(s->front_map[1].physical == p0);
    assert(s->uprf_free.count == UPRF_SIZE - 1);
    assert(freelist_alloc(&s->uprf_free) == p1);
    assert(s->ucprf_free.count == UCPRF_SIZE);
    assert(s->rob.count == 2 && s->rob.tail == 2 && !s->rob.entry[2].valid);
    assert(s->lsq.count == 1 && s->lsq.tail == 1);
    assert(s->rs[FU_INT][0].valid && !s->rs[FU_INT][1].valid);
    assert(!s->fu_int.valid && !s->dispatch.valid && !s->bus[BUS_INT].valid);
    assert(s->checkpoint[cp].valid && !s->checkpoint[1].valid);

    state_checkpoint_release(s, cp);
    assert(!s->checkpoint[cp].valid);
    cpu_stop(cpu);
    return 0;
}
