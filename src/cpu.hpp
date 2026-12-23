#pragma once

#include "memory.hpp"
#include "state.hpp"
#include "types.hpp"

struct Flags
{
    bool zero = false;
    bool subtract = false;
    bool half_carry = false;
    bool carry = false;
};

struct Registers
{
    Word sp = 0;
    Word pc = 0;
    Byte a = 0;
    Byte b = 0;
    Byte c = 0;
    Byte d = 0;
    Byte e = 0;
    Byte f = 0;
    Byte h = 0;
    Byte l = 0;
};

class CPU
{
public:
    static constexpr Byte FlagZeroMask = 0x80;
    static constexpr Byte FlagSubtractMask = 0x40;
    static constexpr Byte FlagHalfCarryMask = 0x20;
    static constexpr Byte FlagCarryMask = 0x10;
    static constexpr Byte FlagStorageMask = 0xF0;

    static constexpr Word InterruptEnableAddress = 0xFFFF;
    static constexpr Word InterruptFlagsAddress = 0xFF0F;
    static constexpr Byte InterruptBitMask = 0x1F;
    static constexpr Word InterruptVectorBase = 0x0040;
    static constexpr Word InterruptVectorStride = 0x0008;
    static constexpr unsigned InterruptServiceCycles = 20;
    static constexpr unsigned HaltedStepCycles = 4;
    static constexpr Word HighRamBase = 0xFF00;

    Registers registers;
    bool ime = false;
    bool halted = false;
    bool stopped = false;

    CPU() noexcept;
    // Post-boot register state (PC=0x0100, standard DMG boot register values).
    void Reset() noexcept;
    // Power-on state before the boot ROM runs (PC=0, SP=0, registers cleared).
    void ResetPreBoot() noexcept;

    // Execute one instruction (or service a pending interrupt). Returns T-cycles consumed.
    unsigned Step(Memory &memory) noexcept;

    [[nodiscard]] CpuState CaptureState() const noexcept;
    void RestoreState(const CpuState &state) noexcept;

private:
    enum class Reg8 : unsigned
    {
        B,
        C,
        D,
        E,
        H,
        L,
        MemHL,
        A,
    };

    enum class Reg16 : unsigned
    {
        BC,
        DE,
        HL,
        SP,
    };

    enum class Condition : unsigned
    {
        NZ,
        Z,
        NC,
        C,
    };

    enum class AluOperation : unsigned
    {
        Add,
        Adc,
        Sub,
        Sbc,
        And,
        Xor,
        Or,
        Cp,
    };

    enum class CbGroup : unsigned
    {
        Rotate,
        Bit,
        Res,
        Set,
    };

    enum class CbRotate : unsigned
    {
        Rlc,
        Rrc,
        Rl,
        Rr,
        Sla,
        Sra,
        Swap,
        Srl,
    };

    bool ei_pending_ = false;
    bool halt_bug_ = false;
    unsigned step_cycles_ = 0;

    [[nodiscard]] constexpr bool FlagZ() const noexcept { return (registers.f & FlagZeroMask) != 0; }
    [[nodiscard]] constexpr bool FlagN() const noexcept { return (registers.f & FlagSubtractMask) != 0; }
    [[nodiscard]] constexpr bool FlagH() const noexcept { return (registers.f & FlagHalfCarryMask) != 0; }
    [[nodiscard]] constexpr bool FlagC() const noexcept { return (registers.f & FlagCarryMask) != 0; }
    void SetFlags(bool z, bool n, bool h, bool c) noexcept;

    [[nodiscard]] constexpr Word HL() const noexcept
    {
        return static_cast<Word>((static_cast<Word>(registers.h) << 8) | registers.l);
    }
    void SetHL(Word value) noexcept;

    [[nodiscard]] Byte PendingInterrupts(Memory &memory) const noexcept;

    void TickM(Memory &memory) noexcept;
    [[nodiscard]] Byte ReadCycle(Memory &memory, Word address) noexcept;
    void WriteCycle(Memory &memory, Word address, Byte value) noexcept;
    [[nodiscard]] Byte Fetch8(Memory &memory) noexcept;
    [[nodiscard]] Word Fetch16(Memory &memory) noexcept;
    void Push16(Memory &memory, Word value) noexcept;
    [[nodiscard]] Word Pop16(Memory &memory) noexcept;

    [[nodiscard]] Byte GetR8(Memory &memory, Reg8 index) noexcept;
    void SetR8(Memory &memory, Reg8 index, Byte value) noexcept;
    [[nodiscard]] Word GetR16(Reg16 index) const noexcept;
    void SetR16(Reg16 index, Word value) noexcept;

    [[nodiscard]] bool CheckCondition(Condition condition) const noexcept;
    void AluOp(AluOperation operation, Byte value) noexcept;
    void IncR8(Memory &memory, Reg8 index) noexcept;
    void DecR8(Memory &memory, Reg8 index) noexcept;
    void RotateA(unsigned opcode) noexcept;
    void ExecuteDaa() noexcept;
    void ExecuteCb(Memory &memory) noexcept;
    void ServiceInterrupt(Memory &memory) noexcept;
};
