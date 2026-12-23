#include "cpu.hpp"

#include <bit>
#include <utility>

namespace
{
constexpr Byte kBit0Mask = 0x01;
constexpr Byte kBit7Mask = 0x80;
constexpr Byte kClearBit0Mask = 0xFE;
constexpr Byte kClearBit7Mask = 0x7F;
constexpr Byte kLowNibbleMask = 0x0F;
constexpr unsigned kByteMask = 0xFFu;
constexpr unsigned kPageOffsetMask = 0x0FFFu;

constexpr unsigned kRegisterMask = 0x07u;
constexpr unsigned kPairMask = 0x03u;
constexpr unsigned kOpcodeRegShift = 3u;
constexpr unsigned kOpcodePairShift = 4u;
constexpr unsigned kCbGroupShift = 6u;
constexpr unsigned kCbBitShift = 3u;

constexpr Byte kCbPrefixOpcode = 0xCB;
constexpr Byte kHaltOpcode = 0x76;

constexpr Byte kDaaHighAdjust = 0x60;
constexpr Byte kDaaLowAdjust = 0x06;
constexpr Byte kDaaLowThreshold = 0x09;
constexpr Byte kDaaHighThreshold = 0x99;

constexpr Byte RotateLeftThroughCarry(Byte value, bool carry_in) noexcept
{
    return static_cast<Byte>((std::rotl(value, 1) & kClearBit0Mask) |
                             (carry_in ? kBit0Mask : 0));
}

constexpr Byte RotateRightThroughCarry(Byte value, bool carry_in) noexcept
{
    return static_cast<Byte>((std::rotr(value, 1) & kClearBit7Mask) |
                             (carry_in ? kBit7Mask : 0));
}

struct CbRotateResult
{
    Byte value;
    bool carry;
};
} // namespace

CPU::CPU() noexcept
{
    Reset();
}

void CPU::Reset() noexcept
{
    registers = {};
    registers.pc = 0x0100;
    registers.sp = 0xFFFE;
    registers.a = 0x01;
    registers.f = 0xB0;
    registers.b = 0x00;
    registers.c = 0x13;
    registers.d = 0x00;
    registers.e = 0xD8;
    registers.h = 0x01;
    registers.l = 0x4D;
    ime = false;
    halted = false;
    stopped = false;
    ei_pending_ = false;
    halt_bug_ = false;
}

void CPU::ResetPreBoot() noexcept
{
    registers = {};
    ime = false;
    halted = false;
    stopped = false;
    ei_pending_ = false;
    halt_bug_ = false;
}

void CPU::SetFlags(bool z, bool n, bool h, bool c) noexcept
{
    registers.f = static_cast<Byte>((z ? FlagZeroMask : 0) |
                                    (n ? FlagSubtractMask : 0) |
                                    (h ? FlagHalfCarryMask : 0) |
                                    (c ? FlagCarryMask : 0));
}

void CPU::SetHL(Word value) noexcept
{
    registers.h = static_cast<Byte>(value >> 8);
    registers.l = static_cast<Byte>(value & kByteMask);
}

Byte CPU::PendingInterrupts(Memory &memory) const noexcept
{
    return static_cast<Byte>(memory.Read(InterruptEnableAddress) &
                             memory.Read(InterruptFlagsAddress) &
                             InterruptBitMask);
}

void CPU::TickM(Memory &memory) noexcept
{
    memory.TickCpuCycle(4);
    step_cycles_ += 4;
}

Byte CPU::ReadCycle(Memory &memory, Word address) noexcept
{
    const Byte value = memory.Read(address);
    TickM(memory);
    return value;
}

void CPU::WriteCycle(Memory &memory, Word address, Byte value) noexcept
{
    memory.Write(address, value);
    TickM(memory);
}

Byte CPU::Fetch8(Memory &memory) noexcept
{
    const Byte value = ReadCycle(memory, registers.pc);
    if (halt_bug_)
    {
        halt_bug_ = false;
    }
    else
    {
        registers.pc = static_cast<Word>(registers.pc + 1);
    }
    return value;
}

Word CPU::Fetch16(Memory &memory) noexcept
{
    const Byte low = Fetch8(memory);
    const Byte high = Fetch8(memory);
    return static_cast<Word>(low | (static_cast<Word>(high) << 8));
}

void CPU::Push16(Memory &memory, Word value) noexcept
{
    registers.sp = static_cast<Word>(registers.sp - 1);
    WriteCycle(memory, registers.sp, static_cast<Byte>(value >> 8));
    registers.sp = static_cast<Word>(registers.sp - 1);
    WriteCycle(memory, registers.sp, static_cast<Byte>(value & kByteMask));
}

Word CPU::Pop16(Memory &memory) noexcept
{
    const Byte low = ReadCycle(memory, registers.sp);
    registers.sp = static_cast<Word>(registers.sp + 1);
    const Byte high = ReadCycle(memory, registers.sp);
    registers.sp = static_cast<Word>(registers.sp + 1);
    return static_cast<Word>(low | (static_cast<Word>(high) << 8));
}

Byte CPU::GetR8(Memory &memory, Reg8 index) noexcept
{
    using enum Reg8;
    switch (index)
    {
    case B:
        return registers.b;
    case C:
        return registers.c;
    case D:
        return registers.d;
    case E:
        return registers.e;
    case H:
        return registers.h;
    case L:
        return registers.l;
    case MemHL:
        return ReadCycle(memory, HL());
    case A:
        return registers.a;
    }
    std::unreachable();
}

void CPU::SetR8(Memory &memory, Reg8 index, Byte value) noexcept
{
    using enum Reg8;
    switch (index)
    {
    case B:
        registers.b = value;
        return;
    case C:
        registers.c = value;
        return;
    case D:
        registers.d = value;
        return;
    case E:
        registers.e = value;
        return;
    case H:
        registers.h = value;
        return;
    case L:
        registers.l = value;
        return;
    case MemHL:
        WriteCycle(memory, HL(), value);
        return;
    case A:
        registers.a = value;
        return;
    }
    std::unreachable();
}

Word CPU::GetR16(Reg16 index) const noexcept
{
    using enum Reg16;
    switch (index)
    {
    case BC:
        return static_cast<Word>((static_cast<Word>(registers.b) << 8) | registers.c);
    case DE:
        return static_cast<Word>((static_cast<Word>(registers.d) << 8) | registers.e);
    case HL:
        return this->HL();
    case SP:
        return registers.sp;
    }
    std::unreachable();
}

void CPU::SetR16(Reg16 index, Word value) noexcept
{
    using enum Reg16;
    switch (index)
    {
    case BC:
        registers.b = static_cast<Byte>(value >> 8);
        registers.c = static_cast<Byte>(value & kByteMask);
        return;
    case DE:
        registers.d = static_cast<Byte>(value >> 8);
        registers.e = static_cast<Byte>(value & kByteMask);
        return;
    case HL:
        SetHL(value);
        return;
    case SP:
        registers.sp = value;
        return;
    }
    std::unreachable();
}

bool CPU::CheckCondition(Condition condition) const noexcept
{
    using enum Condition;
    switch (condition)
    {
    case NZ:
        return !FlagZ();
    case Z:
        return FlagZ();
    case NC:
        return !FlagC();
    case C:
        return FlagC();
    }
    std::unreachable();
}

void CPU::AluOp(AluOperation operation, Byte value) noexcept
{
    using enum AluOperation;
    switch (operation)
    {
    case Add:
    {
        const unsigned result = static_cast<unsigned>(registers.a) + value;
        SetFlags((result & kByteMask) == 0, false,
                 ((registers.a & kLowNibbleMask) + (value & kLowNibbleMask)) > kLowNibbleMask,
                 result > kByteMask);
        registers.a = static_cast<Byte>(result & kByteMask);
        return;
    }
    case Adc:
    {
        const unsigned carry = FlagC() ? 1u : 0u;
        const unsigned result = static_cast<unsigned>(registers.a) + value + carry;
        SetFlags((result & kByteMask) == 0, false,
                 ((registers.a & kLowNibbleMask) + (value & kLowNibbleMask) + carry) > kLowNibbleMask,
                 result > kByteMask);
        registers.a = static_cast<Byte>(result & kByteMask);
        return;
    }
    case Sub:
    {
        const Byte result = static_cast<Byte>(registers.a - value);
        SetFlags(result == 0, true,
                 (registers.a & kLowNibbleMask) < (value & kLowNibbleMask),
                 registers.a < value);
        registers.a = result;
        return;
    }
    case Sbc:
    {
        const unsigned carry = FlagC() ? 1u : 0u;
        const unsigned subtrahend = static_cast<unsigned>(value) + carry;
        const Byte result = static_cast<Byte>(static_cast<unsigned>(registers.a) - subtrahend);
        SetFlags(result == 0, true,
                 (registers.a & kLowNibbleMask) < ((value & kLowNibbleMask) + carry),
                 static_cast<unsigned>(registers.a) < subtrahend);
        registers.a = result;
        return;
    }
    case And:
        registers.a = static_cast<Byte>(registers.a & value);
        SetFlags(registers.a == 0, false, true, false);
        return;
    case Xor:
        registers.a = static_cast<Byte>(registers.a ^ value);
        SetFlags(registers.a == 0, false, false, false);
        return;
    case Or:
        registers.a = static_cast<Byte>(registers.a | value);
        SetFlags(registers.a == 0, false, false, false);
        return;
    case Cp:
    {
        const Byte result = static_cast<Byte>(registers.a - value);
        SetFlags(result == 0, true,
                 (registers.a & kLowNibbleMask) < (value & kLowNibbleMask),
                 registers.a < value);
        return;
    }
    }
    std::unreachable();
}

void CPU::IncR8(Memory &memory, Reg8 index) noexcept
{
    const Byte value = GetR8(memory, index);
    const Byte result = static_cast<Byte>(value + 1);
    SetR8(memory, index, result);
    const bool carry = FlagC();
    SetFlags(result == 0, false, (value & kLowNibbleMask) == kLowNibbleMask, carry);
}

void CPU::DecR8(Memory &memory, Reg8 index) noexcept
{
    const Byte value = GetR8(memory, index);
    const Byte result = static_cast<Byte>(value - 1);
    SetR8(memory, index, result);
    const bool carry = FlagC();
    SetFlags(result == 0, true, (value & kLowNibbleMask) == 0, carry);
}

void CPU::RotateA(unsigned opcode) noexcept
{
    const bool old_carry = FlagC();
    bool carry = false;
    switch (opcode)
    {
    case 0x07: // RLCA
        carry = (registers.a & kBit7Mask) != 0;
        registers.a = std::rotl(registers.a, 1);
        break;
    case 0x0F: // RRCA
        carry = (registers.a & kBit0Mask) != 0;
        registers.a = std::rotr(registers.a, 1);
        break;
    case 0x17: // RLA
        carry = (registers.a & kBit7Mask) != 0;
        registers.a = RotateLeftThroughCarry(registers.a, old_carry);
        break;
    case 0x1F: // RRA
        carry = (registers.a & kBit0Mask) != 0;
        registers.a = RotateRightThroughCarry(registers.a, old_carry);
        break;
    default:
        break;
    }
    SetFlags(false, false, false, carry);
}

void CPU::ExecuteDaa() noexcept
{
    Byte a = registers.a;
    bool carry = FlagC();
    const bool subtract = FlagN();

    if (!subtract)
    {
        if (carry || a > kDaaHighThreshold)
        {
            a = static_cast<Byte>(a + kDaaHighAdjust);
            carry = true;
        }
        if (FlagH() || (a & kLowNibbleMask) > kDaaLowThreshold)
        {
            a = static_cast<Byte>(a + kDaaLowAdjust);
        }
    }
    else
    {
        if (carry)
        {
            a = static_cast<Byte>(a - kDaaHighAdjust);
        }
        if (FlagH())
        {
            a = static_cast<Byte>(a - kDaaLowAdjust);
        }
    }

    registers.a = a;
    SetFlags(a == 0, subtract, false, carry);
}

void CPU::ExecuteCb(Memory &memory) noexcept
{
    const Byte cb = Fetch8(memory);
    const Reg8 reg = static_cast<Reg8>(cb & kRegisterMask);
    const CbGroup group = static_cast<CbGroup>((cb >> kCbGroupShift) & kPairMask);
    const unsigned bit = (cb >> kCbBitShift) & kRegisterMask;

    using enum CbGroup;
    switch (group)
    {
    case Rotate:
    {
        const Byte value = GetR8(memory, reg);
        const bool old_carry = FlagC();
        const CbRotate kind = static_cast<CbRotate>((cb >> kCbBitShift) & kRegisterMask);
        const CbRotateResult result = [&]() noexcept -> CbRotateResult {
            using enum CbRotate;
            switch (kind)
            {
            case Rlc:
                return {std::rotl(value, 1), (value & kBit7Mask) != 0};
            case Rrc:
                return {std::rotr(value, 1), (value & kBit0Mask) != 0};
            case Rl:
                return {RotateLeftThroughCarry(value, old_carry), (value & kBit7Mask) != 0};
            case Rr:
                return {RotateRightThroughCarry(value, old_carry), (value & kBit0Mask) != 0};
            case Sla:
                return {static_cast<Byte>(value << 1), (value & kBit7Mask) != 0};
            case Sra:
                return {static_cast<Byte>((value >> 1) | (value & kBit7Mask)),
                        (value & kBit0Mask) != 0};
            case Swap:
                return {std::rotl(value, 4), false};
            case Srl:
                return {static_cast<Byte>(value >> 1), (value & kBit0Mask) != 0};
            }
            std::unreachable();
        }();

        SetR8(memory, reg, result.value);
        SetFlags(result.value == 0, false, false, result.carry);
        break;
    }
    case Bit:
    {
        const Byte value = GetR8(memory, reg);
        const bool zero = ((value >> bit) & kBit0Mask) == 0;
        SetFlags(zero, false, true, FlagC());
        break;
    }
    case Res:
    {
        const Byte value = static_cast<Byte>(GetR8(memory, reg) & ~(1u << bit));
        SetR8(memory, reg, value);
        break;
    }
    case Set:
    {
        const Byte value = static_cast<Byte>(GetR8(memory, reg) | (1u << bit));
        SetR8(memory, reg, value);
        break;
    }
    }
}

void CPU::ServiceInterrupt(Memory &memory) noexcept
{
    ime = false;
    ei_pending_ = false;

    // Two internal wait M-cycles before the PC pushes.
    TickM(memory);
    TickM(memory);

    // Push PC high byte. If SP points at 0xFFFF this write lands on IE and
    // can change/cancel the interrupt being dispatched, so pending interrupts
    // are re-sampled afterwards.
    registers.sp = static_cast<Word>(registers.sp - 1);
    WriteCycle(memory, registers.sp, static_cast<Byte>(registers.pc >> 8));

    const Byte refreshed_pending = static_cast<Byte>(
        memory.Read(InterruptEnableAddress) & memory.Read(InterruptFlagsAddress) &
        InterruptBitMask);
    unsigned index = 0;
    bool cancelled = false;
    if (refreshed_pending == 0)
    {
        cancelled = true;
    }
    else
    {
        index = static_cast<unsigned>(std::countr_zero(static_cast<unsigned>(refreshed_pending)));
    }

    // Push PC low byte. A write here (SP = 1 -> 0xFFFF) is too late to cancel
    // the dispatch.
    registers.sp = static_cast<Word>(registers.sp - 1);
    WriteCycle(memory, registers.sp, static_cast<Byte>(registers.pc & kByteMask));

    // Final cycle: clear the serviced IF bit and jump to the vector. A
    // cancelled dispatch leaves IF untouched and ends up at address 0.
    if (cancelled)
    {
        registers.pc = 0;
    }
    else
    {
        const Byte interrupt_flags = memory.Read(InterruptFlagsAddress);
        memory.Write(InterruptFlagsAddress, static_cast<Byte>(interrupt_flags & ~(1u << index)));
        registers.pc = static_cast<Word>(InterruptVectorBase + InterruptVectorStride * index);
    }
    TickM(memory);
}

unsigned CPU::Step(Memory &memory) noexcept
{
    step_cycles_ = 0;
    registers.f = static_cast<Byte>(registers.f & FlagStorageMask);

    if (halted)
    {
        if (PendingInterrupts(memory) != 0)
        {
            halted = false;
            TickM(memory);
            return step_cycles_;
        }
        TickM(memory);
        if (PendingInterrupts(memory) != 0)
        {
            halted = false;
        }
        return step_cycles_;
    }

    const Byte interrupt_enable = memory.Read(InterruptEnableAddress);
    const Byte interrupt_flags = memory.Read(InterruptFlagsAddress);
    const Byte pending = static_cast<Byte>(interrupt_enable & interrupt_flags & InterruptBitMask);
    if (ime && pending != 0)
    {
        ServiceInterrupt(memory);
        return step_cycles_;
    }

    const bool apply_pending_ei = ei_pending_;
    bool cancelled_ei = false;
    bool was_ei = false;

    const Byte opcode = Fetch8(memory);

    if (opcode == kCbPrefixOpcode)
    {
        ExecuteCb(memory);
    }
    else if (opcode >= 0x40 && opcode <= 0x7F)
    {
        if (opcode == kHaltOpcode)
        {
            if (!ime && PendingInterrupts(memory) != 0)
            {
                halt_bug_ = true;
            }
            else
            {
                halted = true;
            }
        }
        else
        {
            const Reg8 dst = static_cast<Reg8>((opcode >> kOpcodeRegShift) & kRegisterMask);
            const Reg8 src = static_cast<Reg8>(opcode & kRegisterMask);
            const Byte value = GetR8(memory, src);
            SetR8(memory, dst, value);
        }
    }
    else if (opcode >= 0x80 && opcode <= 0xBF)
    {
        const AluOperation operation =
            static_cast<AluOperation>((opcode >> kOpcodeRegShift) & kRegisterMask);
        const Reg8 src = static_cast<Reg8>(opcode & kRegisterMask);
        const Byte value = GetR8(memory, src);
        AluOp(operation, value);
    }
    else if (opcode < 0x40 && (opcode & kRegisterMask) == 0x06u) // LD r,n
    {
        const Reg8 index = static_cast<Reg8>((opcode >> kOpcodeRegShift) & kRegisterMask);
        const Byte value = Fetch8(memory);
        SetR8(memory, index, value);
    }
    else if (opcode < 0x40 &&
             ((opcode & kRegisterMask) == 0x04u || (opcode & kRegisterMask) == 0x05u)) // INC/DEC r
    {
        const Reg8 index = static_cast<Reg8>((opcode >> kOpcodeRegShift) & kRegisterMask);
        if ((opcode & kRegisterMask) == 0x04u)
        {
            IncR8(memory, index);
        }
        else
        {
            DecR8(memory, index);
        }
    }
    else if (opcode < 0x40 && (opcode & 0x0Fu) == 0x01u) // LD rr,nn
    {
        const Reg16 index = static_cast<Reg16>((opcode >> kOpcodePairShift) & kPairMask);
        SetR16(index, Fetch16(memory));
    }
    else if (opcode < 0x40 &&
             ((opcode & 0x0Fu) == 0x03u || (opcode & 0x0Fu) == 0x0Bu)) // INC/DEC rr
    {
        const Reg16 index = static_cast<Reg16>((opcode >> kOpcodePairShift) & kPairMask);
        const Word value = GetR16(index);
        TickM(memory);
        if ((opcode & 0x0Fu) == 0x03u)
        {
            SetR16(index, static_cast<Word>(value + 1));
        }
        else
        {
            SetR16(index, static_cast<Word>(value - 1));
        }
    }
    else if (opcode < 0x40 && (opcode & 0x0Fu) == 0x09u) // ADD HL,rr
    {
        const Reg16 index = static_cast<Reg16>((opcode >> kOpcodePairShift) & kPairMask);
        const Word hl = HL();
        const Word rr = GetR16(index);
        const unsigned result = static_cast<unsigned>(hl) + rr;
        const bool half_carry = ((hl & kPageOffsetMask) + (rr & kPageOffsetMask)) > kPageOffsetMask;
        const bool carry = result > 0xFFFFu;
        const bool z = FlagZ();
        TickM(memory);
        SetHL(static_cast<Word>(result & 0xFFFFu));
        SetFlags(z, false, half_carry, carry);
    }
    else
    {
        switch (opcode)
        {
        case 0x00: // NOP
            break;
        case 0x02: // LD (BC),A
            WriteCycle(memory, GetR16(Reg16::BC), registers.a);
            break;
        case 0x07: // RLCA
        case 0x0F: // RRCA
        case 0x17: // RLA
        case 0x1F: // RRA
            RotateA(opcode);
            break;
        case 0x08: // LD (a16),SP
        {
            const Word address = Fetch16(memory);
            WriteCycle(memory, address, static_cast<Byte>(registers.sp & kByteMask));
            WriteCycle(memory, static_cast<Word>(address + 1), static_cast<Byte>(registers.sp >> 8));
            break;
        }
        case 0x0A: // LD A,(BC)
            registers.a = ReadCycle(memory, GetR16(Reg16::BC));
            break;
        case 0x10: // STOP (treat as 2-byte NOP)
            if (halt_bug_)
            {
                halt_bug_ = false;
            }
            else
            {
                registers.pc = static_cast<Word>(registers.pc + 1);
            }
            break;
        case 0x12: // LD (DE),A
            WriteCycle(memory, GetR16(Reg16::DE), registers.a);
            break;
        case 0x18: // JR e
        {
            const SByte offset = static_cast<SByte>(Fetch8(memory));
            TickM(memory);
            registers.pc = static_cast<Word>(static_cast<int>(registers.pc) + offset);
            break;
        }
        case 0x1A: // LD A,(DE)
            registers.a = ReadCycle(memory, GetR16(Reg16::DE));
            break;
        case 0x20: // JR NZ,e
        case 0x28: // JR Z,e
        case 0x30: // JR NC,e
        case 0x38: // JR C,e
        {
            const SByte offset = static_cast<SByte>(Fetch8(memory));
            const Condition condition = static_cast<Condition>((opcode - 0x20u) >> 3);
            if (CheckCondition(condition))
            {
                TickM(memory);
                registers.pc = static_cast<Word>(static_cast<int>(registers.pc) + offset);
            }
            break;
        }
        case 0x22: // LD (HL+),A
        {
            const Word hl = HL();
            WriteCycle(memory, hl, registers.a);
            SetHL(static_cast<Word>(hl + 1));
            break;
        }
        case 0x27: // DAA
            ExecuteDaa();
            break;
        case 0x2A: // LD A,(HL+)
        {
            const Word hl = HL();
            registers.a = ReadCycle(memory, hl);
            SetHL(static_cast<Word>(hl + 1));
            break;
        }
        case 0x2F: // CPL
            registers.a = static_cast<Byte>(~registers.a);
            SetFlags(FlagZ(), true, true, FlagC());
            break;
        case 0x32: // LD (HL-),A
        {
            const Word hl = HL();
            WriteCycle(memory, hl, registers.a);
            SetHL(static_cast<Word>(hl - 1));
            break;
        }
        case 0x37: // SCF
            SetFlags(FlagZ(), false, false, true);
            break;
        case 0x3A: // LD A,(HL-)
        {
            const Word hl = HL();
            registers.a = ReadCycle(memory, hl);
            SetHL(static_cast<Word>(hl - 1));
            break;
        }
        case 0x3F: // CCF
            SetFlags(FlagZ(), false, false, !FlagC());
            break;

        case 0xC0: // RET NZ
        case 0xC8: // RET Z
        case 0xD0: // RET NC
        case 0xD8: // RET C
        {
            const Condition condition =
                static_cast<Condition>((opcode >> kOpcodeRegShift) & kPairMask);
            TickM(memory);
            if (CheckCondition(condition))
            {
                registers.pc = Pop16(memory);
                TickM(memory);
            }
            break;
        }
        case 0xC1: // POP BC
            SetR16(Reg16::BC, Pop16(memory));
            break;
        case 0xD1: // POP DE
            SetR16(Reg16::DE, Pop16(memory));
            break;
        case 0xE1: // POP HL
            SetR16(Reg16::HL, Pop16(memory));
            break;
        case 0xF1: // POP AF
        {
            const Word value = Pop16(memory);
            registers.a = static_cast<Byte>(value >> 8);
            registers.f = static_cast<Byte>(value & FlagStorageMask);
            break;
        }
        case 0xC2: // JP NZ,a16
        case 0xCA: // JP Z,a16
        case 0xD2: // JP NC,a16
        case 0xDA: // JP C,a16
        {
            const Word address = Fetch16(memory);
            const Condition condition =
                static_cast<Condition>((opcode >> kOpcodeRegShift) & kPairMask);
            if (CheckCondition(condition))
            {
                TickM(memory);
                registers.pc = address;
            }
            break;
        }
        case 0xC3: // JP a16
        {
            const Word address = Fetch16(memory);
            TickM(memory);
            registers.pc = address;
            break;
        }
        case 0xC4: // CALL NZ,a16
        case 0xCC: // CALL Z,a16
        case 0xD4: // CALL NC,a16
        case 0xDC: // CALL C,a16
        {
            const Word address = Fetch16(memory);
            const Condition condition =
                static_cast<Condition>((opcode >> kOpcodeRegShift) & kPairMask);
            if (CheckCondition(condition))
            {
                TickM(memory);
                Push16(memory, registers.pc);
                registers.pc = address;
            }
            break;
        }
        case 0xC5: // PUSH BC
            TickM(memory);
            Push16(memory, GetR16(Reg16::BC));
            break;
        case 0xD5: // PUSH DE
            TickM(memory);
            Push16(memory, GetR16(Reg16::DE));
            break;
        case 0xE5: // PUSH HL
            TickM(memory);
            Push16(memory, GetR16(Reg16::HL));
            break;
        case 0xF5: // PUSH AF
            TickM(memory);
            Push16(memory, static_cast<Word>((static_cast<Word>(registers.a) << 8) |
                                             (registers.f & FlagStorageMask)));
            break;
        case 0xC6: // ADD A,n
        case 0xCE: // ADC A,n
        case 0xD6: // SUB n
        case 0xDE: // SBC A,n
        case 0xE6: // AND n
        case 0xEE: // XOR n
        case 0xF6: // OR n
        case 0xFE: // CP n
        {
            const Byte value = Fetch8(memory);
            const AluOperation operation =
                static_cast<AluOperation>((opcode >> kOpcodeRegShift) & kRegisterMask);
            AluOp(operation, value);
            break;
        }
        case 0xC7: // RST 00h
        case 0xCF: // RST 08h
        case 0xD7: // RST 10h
        case 0xDF: // RST 18h
        case 0xE7: // RST 20h
        case 0xEF: // RST 28h
        case 0xF7: // RST 30h
        case 0xFF: // RST 38h
            TickM(memory);
            Push16(memory, registers.pc);
            registers.pc = static_cast<Word>(opcode & 0x38u);
            break;
        case 0xC9: // RET
        {
            const Word target = Pop16(memory);
            TickM(memory);
            registers.pc = target;
            break;
        }
        case 0xCD: // CALL a16
        {
            const Word address = Fetch16(memory);
            TickM(memory);
            Push16(memory, registers.pc);
            registers.pc = address;
            break;
        }
        case 0xD9: // RETI
        {
            const Word target = Pop16(memory);
            TickM(memory);
            registers.pc = target;
            ime = true;
            ei_pending_ = false;
            break;
        }
        case 0xE0: // LDH (a8),A
        {
            const Word address = static_cast<Word>(HighRamBase | Fetch8(memory));
            WriteCycle(memory, address, registers.a);
            break;
        }
        case 0xF0: // LDH A,(a8)
        {
            const Word address = static_cast<Word>(HighRamBase | Fetch8(memory));
            registers.a = ReadCycle(memory, address);
            break;
        }
        case 0xE2: // LD (C),A
            WriteCycle(memory, static_cast<Word>(HighRamBase | registers.c), registers.a);
            break;
        case 0xF2: // LD A,(C)
            registers.a = ReadCycle(memory, static_cast<Word>(HighRamBase | registers.c));
            break;
        case 0xE8: // ADD SP,e8
        {
            const SByte offset = static_cast<SByte>(Fetch8(memory));
            TickM(memory);
            TickM(memory);
            const Byte low = static_cast<Byte>(offset);
            const Word sp = registers.sp;
            const bool half_carry = ((sp & kLowNibbleMask) + (low & kLowNibbleMask)) > kLowNibbleMask;
            const bool carry = ((sp & kByteMask) + low) > kByteMask;
            registers.sp = static_cast<Word>(static_cast<int>(sp) + offset);
            SetFlags(false, false, half_carry, carry);
            break;
        }
        case 0xF8: // LD HL,SP+e8
        {
            const SByte offset = static_cast<SByte>(Fetch8(memory));
            TickM(memory);
            const Byte low = static_cast<Byte>(offset);
            const Word sp = registers.sp;
            const bool half_carry = ((sp & kLowNibbleMask) + (low & kLowNibbleMask)) > kLowNibbleMask;
            const bool carry = ((sp & kByteMask) + low) > kByteMask;
            SetHL(static_cast<Word>(static_cast<int>(sp) + offset));
            SetFlags(false, false, half_carry, carry);
            break;
        }
        case 0xE9: // JP HL
            registers.pc = HL();
            break;
        case 0xEA: // LD (a16),A
        {
            const Word address = Fetch16(memory);
            WriteCycle(memory, address, registers.a);
            break;
        }
        case 0xFA: // LD A,(a16)
        {
            const Word address = Fetch16(memory);
            registers.a = ReadCycle(memory, address);
            break;
        }
        case 0xF9: // LD SP,HL
            TickM(memory);
            registers.sp = HL();
            break;
        case 0xF3: // DI
            ime = false;
            ei_pending_ = false;
            cancelled_ei = true;
            break;
        case 0xFB: // EI
            ei_pending_ = true;
            was_ei = true;
            break;
        default: // Undefined opcodes behave as NOP
            break;
        }
    }

    if (apply_pending_ei && !cancelled_ei)
    {
        ime = true;
        if (!was_ei)
        {
            ei_pending_ = false;
        }
    }

    return step_cycles_;
}

CpuState CPU::CaptureState() const noexcept
{
    CpuState state;
    state.sp = registers.sp;
    state.pc = registers.pc;
    state.a = registers.a;
    state.b = registers.b;
    state.c = registers.c;
    state.d = registers.d;
    state.e = registers.e;
    state.f = registers.f;
    state.h = registers.h;
    state.l = registers.l;
    state.ime = ime;
    state.halted = halted;
    state.stopped = stopped;
    state.ei_pending = ei_pending_;
    state.halt_bug = halt_bug_;
    return state;
}

void CPU::RestoreState(const CpuState &state) noexcept
{
    registers.sp = state.sp;
    registers.pc = state.pc;
    registers.a = state.a;
    registers.b = state.b;
    registers.c = state.c;
    registers.d = state.d;
    registers.e = state.e;
    registers.f = state.f;
    registers.h = state.h;
    registers.l = state.l;
    ime = state.ime;
    halted = state.halted;
    stopped = state.stopped;
    ei_pending_ = state.ei_pending;
    halt_bug_ = state.halt_bug;
}
