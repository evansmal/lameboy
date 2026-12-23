#include "cpu.hpp"
#include "memory.hpp"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <print>

class FlatMemory : public Memory
{
public:
    std::array<Byte, 65536> data{};

    Byte Read(Word address) noexcept override { return data[address]; }
    void Write(Word address, Byte value) noexcept override { data[address] = value; }
};

static int g_checks = 0;
static int g_failures = 0;

template <typename A, typename B>
static void ExpectEq(A actual, B expected, const char *expression, int line)
{
    ++g_checks;
    const std::int64_t actual_value = static_cast<std::int64_t>(actual);
    const std::int64_t expected_value = static_cast<std::int64_t>(expected);
    if (actual_value != expected_value)
    {
        ++g_failures;
        std::print("FAIL line {}: {} (got {}, expected {})\n",
                   line, expression, actual_value, expected_value);
    }
}

#define EXPECT_EQ(actual, expected) ExpectEq((actual), (expected), #actual, __LINE__)

struct TestEnv
{
    CPU cpu;
    FlatMemory mem;

    TestEnv() { cpu.Reset(); }

    void Load(std::initializer_list<Byte> bytes, Word address = 0x0100)
    {
        Word cursor = address;
        for (const Byte byte : bytes)
        {
            mem.data[cursor] = byte;
            cursor = static_cast<Word>(cursor + 1);
        }
        cpu.registers.pc = address;
    }

    unsigned Step() { return cpu.Step(mem); }
};

static void SetBC(CPU &cpu, Word value)
{
    cpu.registers.b = static_cast<Byte>(value >> 8);
    cpu.registers.c = static_cast<Byte>(value & 0xFF);
}

static void SetDE(CPU &cpu, Word value)
{
    cpu.registers.d = static_cast<Byte>(value >> 8);
    cpu.registers.e = static_cast<Byte>(value & 0xFF);
}

static void SetHL(CPU &cpu, Word value)
{
    cpu.registers.h = static_cast<Byte>(value >> 8);
    cpu.registers.l = static_cast<Byte>(value & 0xFF);
}

static Word GetBC(const CPU &cpu)
{
    return static_cast<Word>((static_cast<Word>(cpu.registers.b) << 8) | cpu.registers.c);
}

static Word GetDE(const CPU &cpu)
{
    return static_cast<Word>((static_cast<Word>(cpu.registers.d) << 8) | cpu.registers.e);
}

static Word GetHL(const CPU &cpu)
{
    return static_cast<Word>((static_cast<Word>(cpu.registers.h) << 8) | cpu.registers.l);
}

static void TestReset()
{
    CPU cpu;
    EXPECT_EQ(cpu.registers.pc, 0x0100);
    EXPECT_EQ(cpu.registers.sp, 0xFFFE);
    EXPECT_EQ(cpu.registers.a, 0x01);
    EXPECT_EQ(cpu.registers.f, 0xB0);
    EXPECT_EQ(cpu.registers.b, 0x00);
    EXPECT_EQ(cpu.registers.c, 0x13);
    EXPECT_EQ(cpu.registers.d, 0x00);
    EXPECT_EQ(cpu.registers.e, 0xD8);
    EXPECT_EQ(cpu.registers.h, 0x01);
    EXPECT_EQ(cpu.registers.l, 0x4D);
    EXPECT_EQ(GetBC(cpu), 0x0013);
    EXPECT_EQ(GetDE(cpu), 0x00D8);
    EXPECT_EQ(GetHL(cpu), 0x014D);
    EXPECT_EQ(cpu.ime, false);
    EXPECT_EQ(cpu.halted, false);
    EXPECT_EQ(cpu.stopped, false);

    cpu.registers.pc = 0x1234;
    cpu.registers.sp = 0x2222;
    cpu.registers.a = 0xAA;
    cpu.registers.f = 0xFF;
    cpu.ime = true;
    cpu.halted = true;
    cpu.stopped = true;
    cpu.Reset();
    EXPECT_EQ(cpu.registers.pc, 0x0100);
    EXPECT_EQ(cpu.registers.sp, 0xFFFE);
    EXPECT_EQ(cpu.registers.a, 0x01);
    EXPECT_EQ(cpu.registers.f, 0xB0);
    EXPECT_EQ(cpu.ime, false);
    EXPECT_EQ(cpu.halted, false);
    EXPECT_EQ(cpu.stopped, false);
}

static void TestLoads()
{
    {
        TestEnv env;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
    }

    // LD r,n
    {
        TestEnv env;
        env.Load({0x06, 0x11, 0x0E, 0x22, 0x16, 0x33, 0x1E, 0x44,
                  0x26, 0x55, 0x2E, 0x66, 0x3E, 0x77});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.b, 0x11);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.c, 0x22);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.d, 0x33);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.e, 0x44);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.h, 0x55);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.l, 0x66);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x77);
        EXPECT_EQ(env.cpu.registers.pc, 0x010E);
    }

    // LD (HL),n
    {
        TestEnv env;
        SetHL(env.cpu, 0xC010);
        env.Load({0x36, 0xAB});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.mem.data[0xC010], 0xAB);
    }

    // LD r,r' matrix (excluding HALT 0x76)
    for (unsigned dst = 0; dst < 8; ++dst)
    {
        for (unsigned src = 0; src < 8; ++src)
        {
            if (dst == 6 && src == 6)
            {
                continue;
            }
            TestEnv env;
            env.cpu.registers.b = 0x11;
            env.cpu.registers.c = 0x22;
            env.cpu.registers.d = 0x33;
            env.cpu.registers.e = 0x44;
            env.cpu.registers.h = 0xC0;
            env.cpu.registers.l = 0x10;
            env.cpu.registers.a = 0x77;
            env.mem.data[0xC010] = 0x99;
            env.Load({static_cast<Byte>(0x40u | (dst << 3) | src)});
            EXPECT_EQ(env.Step(), (dst == 6 || src == 6) ? 8u : 4u);
            Byte expected = 0;
            switch (src)
            {
            case 0: expected = 0x11; break;
            case 1: expected = 0x22; break;
            case 2: expected = 0x33; break;
            case 3: expected = 0x44; break;
            case 4: expected = 0xC0; break;
            case 5: expected = 0x10; break;
            case 6: expected = 0x99; break;
            case 7: expected = 0x77; break;
            default: break;
            }
            Byte actual = 0;
            switch (dst)
            {
            case 0: actual = env.cpu.registers.b; break;
            case 1: actual = env.cpu.registers.c; break;
            case 2: actual = env.cpu.registers.d; break;
            case 3: actual = env.cpu.registers.e; break;
            case 4: actual = env.cpu.registers.h; break;
            case 5: actual = env.cpu.registers.l; break;
            case 6: actual = env.mem.data[0xC010]; break;
            case 7: actual = env.cpu.registers.a; break;
            default: break;
            }
            EXPECT_EQ(actual, expected);
        }
    }

    // LD rr,nn
    {
        TestEnv env;
        env.Load({0x01, 0x34, 0x12, 0x11, 0x78, 0x56,
                  0x21, 0xBC, 0x9A, 0x31, 0xF0, 0xDE});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetBC(env.cpu), 0x1234);
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetDE(env.cpu), 0x5678);
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetHL(env.cpu), 0x9ABC);
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.sp, 0xDEF0);
    }

    // LD (BC),A / LD A,(BC) / LD (DE),A / LD A,(DE)
    {
        TestEnv env;
        SetBC(env.cpu, 0xC100);
        SetDE(env.cpu, 0xC200);
        env.cpu.registers.a = 0x5A;
        env.Load({0x02, 0x12});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.mem.data[0xC100], 0x5A);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.mem.data[0xC200], 0x5A);
        env.mem.data[0xC100] = 0xA1;
        env.mem.data[0xC200] = 0xB2;
        env.cpu.registers.a = 0;
        env.Load({0x0A, 0x1A});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0xA1);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0xB2);
    }

    // LD (HL+),A / LD A,(HL+) / LD (HL-),A / LD A,(HL-)
    {
        TestEnv env;
        SetHL(env.cpu, 0xC300);
        env.cpu.registers.a = 0x42;
        env.Load({0x22, 0x32});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.mem.data[0xC300], 0x42);
        EXPECT_EQ(GetHL(env.cpu), 0xC301);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.mem.data[0xC301], 0x42);
        EXPECT_EQ(GetHL(env.cpu), 0xC300);

        env.mem.data[0xC300] = 0x11;
        env.mem.data[0xC301] = 0x22;
        env.cpu.registers.a = 0;
        env.Load({0x2A, 0x3A});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x11);
        EXPECT_EQ(GetHL(env.cpu), 0xC301);
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x22);
        EXPECT_EQ(GetHL(env.cpu), 0xC300);
    }

    // LDH (n),A / LDH A,(n) / LD (C),A / LD A,(C)
    {
        TestEnv env;
        env.cpu.registers.a = 0x9C;
        env.Load({0xE0, 0x80, 0xF0, 0x80});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.mem.data[0xFF80], 0x9C);
        env.mem.data[0xFF80] = 0x3E;
        env.cpu.registers.a = 0;
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.a, 0x3E);

        env.cpu.registers.c = 0x42;
        env.cpu.registers.a = 0x77;
        env.Load({0xE2, 0xF2});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.mem.data[0xFF42], 0x77);
        env.mem.data[0xFF42] = 0x88;
        env.cpu.registers.a = 0;
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x88);
    }

    // LD (a16),A / LD A,(a16) / LD (a16),SP
    {
        TestEnv env;
        env.cpu.registers.a = 0x6B;
        env.Load({0xEA, 0x34, 0xC1, 0xFA, 0x34, 0xC1});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.mem.data[0xC134], 0x6B);
        env.mem.data[0xC134] = 0x4D;
        env.cpu.registers.a = 0;
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.a, 0x4D);

        env.cpu.registers.sp = 0xABCD;
        env.Load({0x08, 0x00, 0xC0});
        EXPECT_EQ(env.Step(), 20u);
        EXPECT_EQ(env.mem.data[0xC000], 0xCD);
        EXPECT_EQ(env.mem.data[0xC001], 0xAB);
    }

    // STOP consumes the following byte
    {
        TestEnv env;
        env.Load({0x10, 0x00, 0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0102);
    }
}

static void TestAlu()
{
    auto runImmediate = [](Byte opcode, Byte a, Byte value, Byte initial_f,
                           Byte expected_a, Byte expected_f) {
        TestEnv env;
        env.cpu.registers.a = a;
        env.cpu.registers.f = initial_f;
        env.Load({opcode, value});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, expected_a);
        EXPECT_EQ(env.cpu.registers.f, expected_f);
    };

    // ADD
    runImmediate(0xC6, 0x0F, 0x01, 0x00, 0x10, 0x20);
    runImmediate(0xC6, 0xFF, 0x01, 0x00, 0x00, 0xB0);
    runImmediate(0xC6, 0x12, 0x34, 0xF0, 0x46, 0x00);

    // ADC
    runImmediate(0xCE, 0x1F, 0x01, 0x10, 0x21, 0x20);
    runImmediate(0xCE, 0x00, 0xFF, 0x10, 0x00, 0xB0);
    runImmediate(0xCE, 0x00, 0x00, 0x00, 0x00, 0x80);

    // SUB
    runImmediate(0xD6, 0x10, 0x01, 0x00, 0x0F, 0x60);
    runImmediate(0xD6, 0x00, 0x01, 0x00, 0xFF, 0x70);
    runImmediate(0xD6, 0x05, 0x05, 0x00, 0x00, 0xC0);
    runImmediate(0xD6, 0x10, 0x10, 0x10, 0x00, 0xC0);

    // SBC
    runImmediate(0xDE, 0x00, 0x00, 0x10, 0xFF, 0x70);
    runImmediate(0xDE, 0x10, 0x0F, 0x10, 0x00, 0xE0);
    runImmediate(0xDE, 0x05, 0x03, 0x00, 0x02, 0x40);

    // AND
    runImmediate(0xE6, 0xF0, 0x0F, 0xF0, 0x00, 0xA0);
    runImmediate(0xE6, 0xFF, 0x0F, 0x00, 0x0F, 0x20);

    // OR
    runImmediate(0xF6, 0x00, 0x00, 0xF0, 0x00, 0x80);
    runImmediate(0xF6, 0x10, 0x01, 0xE0, 0x11, 0x00);

    // XOR
    runImmediate(0xEE, 0xAA, 0xAA, 0xF0, 0x00, 0x80);
    runImmediate(0xEE, 0xAA, 0x55, 0xF0, 0xFF, 0x00);

    // CP
    runImmediate(0xFE, 0x10, 0x10, 0x00, 0x10, 0xC0);
    runImmediate(0xFE, 0x10, 0x01, 0x00, 0x10, 0x60);
    runImmediate(0xFE, 0x01, 0x10, 0x00, 0x01, 0x50);

    // Register-operand ALU variants and cycle counts
    {
        TestEnv env;
        env.cpu.registers.a = 0x20;
        env.cpu.registers.b = 0x05;
        env.Load({0x80}); // ADD A,B
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x25);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x01;
        env.cpu.registers.a = 0x0F;
        env.Load({0x86}); // ADD A,(HL)
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x10);
        EXPECT_EQ(env.cpu.registers.f, 0x20);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x05;
        env.cpu.registers.a = 0x07;
        env.Load({0x96}); // SUB A,(HL)
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x02);
        EXPECT_EQ(env.cpu.registers.f, 0x40);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x33;
        env.Load({0xBF}); // CP A
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x33);
        EXPECT_EQ(env.cpu.registers.f, 0xC0);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x10;
        env.cpu.registers.b = 0x01;
        env.cpu.registers.f = 0x10;
        env.Load({0x88}); // ADC A,B
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x12);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x10;
        env.cpu.registers.b = 0x01;
        env.cpu.registers.f = 0x10;
        env.Load({0x98}); // SBC A,B
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x0E);
        EXPECT_EQ(env.cpu.registers.f, 0x60);
    }
}

static void TestIncDec()
{
    {
        TestEnv env;
        env.cpu.registers.a = 0x0F;
        env.cpu.registers.f = 0x10;
        env.Load({0x3C}); // INC A
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x10);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
    }
    {
        TestEnv env;
        env.cpu.registers.b = 0xFF;
        env.cpu.registers.f = 0x00;
        env.Load({0x04}); // INC B
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.b, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0xA0);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x10;
        env.cpu.registers.f = 0x10;
        env.Load({0x3D}); // DEC A
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x0F);
        EXPECT_EQ(env.cpu.registers.f, 0x70);
    }
    {
        TestEnv env;
        env.cpu.registers.b = 0x01;
        env.cpu.registers.f = 0x10;
        env.Load({0x05}); // DEC B
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.b, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0xD0);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x0F;
        env.cpu.registers.f = 0x10;
        env.Load({0x34}); // INC (HL)
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.mem.data[0xC000], 0x10);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x10;
        env.cpu.registers.f = 0x10;
        env.Load({0x35}); // DEC (HL)
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.mem.data[0xC000], 0x0F);
        EXPECT_EQ(env.cpu.registers.f, 0x70);
    }
    // Other inc/dec registers
    {
        TestEnv env;
        env.cpu.registers.c = 0x7F;
        env.cpu.registers.d = 0x80;
        env.cpu.registers.e = 0x00;
        env.cpu.registers.h = 0xFE;
        env.cpu.registers.l = 0x01;
        env.cpu.registers.a = 0x0F;
        env.Load({0x0C, 0x15, 0x1C, 0x25, 0x2C, 0x2D, 0x3C});
        EXPECT_EQ(env.Step(), 4u); // INC C
        EXPECT_EQ(env.cpu.registers.c, 0x80);
        EXPECT_EQ(env.Step(), 4u); // DEC D
        EXPECT_EQ(env.cpu.registers.d, 0x7F);
        EXPECT_EQ(env.Step(), 4u); // INC E
        EXPECT_EQ(env.cpu.registers.e, 0x01);
        EXPECT_EQ(env.Step(), 4u); // DEC H
        EXPECT_EQ(env.cpu.registers.h, 0xFD);
        EXPECT_EQ(env.Step(), 4u); // INC L
        EXPECT_EQ(env.cpu.registers.l, 0x02);
        EXPECT_EQ(env.Step(), 4u); // DEC L
        EXPECT_EQ(env.cpu.registers.l, 0x01);
        EXPECT_EQ(env.Step(), 4u); // INC A
        EXPECT_EQ(env.cpu.registers.a, 0x10);
    }
}

static void Test16BitArithmetic()
{
    {
        TestEnv env;
        SetHL(env.cpu, 0x0FFF);
        SetBC(env.cpu, 0x0001);
        env.cpu.registers.f = 0x80;
        env.Load({0x09}); // ADD HL,BC
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(GetHL(env.cpu), 0x1000);
        EXPECT_EQ(env.cpu.registers.f, 0xA0);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xFFFF);
        env.cpu.registers.sp = 0x0001;
        env.cpu.registers.f = 0x00;
        env.Load({0x39}); // ADD HL,SP
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(GetHL(env.cpu), 0x0000);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0x8000);
        env.cpu.registers.f = 0x80;
        env.Load({0x29}); // ADD HL,HL
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(GetHL(env.cpu), 0x0000);
        EXPECT_EQ(env.cpu.registers.f, 0x90);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0x1234);
        SetDE(env.cpu, 0x1111);
        env.Load({0x19}); // ADD HL,DE
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(GetHL(env.cpu), 0x2345);
    }

    // INC/DEC rr
    {
        TestEnv env;
        SetBC(env.cpu, 0xFFFF);
        SetDE(env.cpu, 0x0000);
        SetHL(env.cpu, 0xFFFF);
        env.cpu.registers.sp = 0x0000;
        env.cpu.registers.f = 0x80;
        env.Load({0x03, 0x13, 0x23, 0x33, 0x0B, 0x1B, 0x2B, 0x3B});
        EXPECT_EQ(env.Step(), 8u); // INC BC
        EXPECT_EQ(GetBC(env.cpu), 0x0000);
        EXPECT_EQ(env.Step(), 8u); // INC DE
        EXPECT_EQ(GetDE(env.cpu), 0x0001);
        EXPECT_EQ(env.Step(), 8u); // INC HL
        EXPECT_EQ(GetHL(env.cpu), 0x0000);
        EXPECT_EQ(env.Step(), 8u); // INC SP
        EXPECT_EQ(env.cpu.registers.sp, 0x0001);
        EXPECT_EQ(env.Step(), 8u); // DEC BC
        EXPECT_EQ(GetBC(env.cpu), 0xFFFF);
        EXPECT_EQ(env.Step(), 8u); // DEC DE
        EXPECT_EQ(GetDE(env.cpu), 0x0000);
        EXPECT_EQ(env.Step(), 8u); // DEC HL
        EXPECT_EQ(GetHL(env.cpu), 0xFFFF);
        EXPECT_EQ(env.Step(), 8u); // DEC SP
        EXPECT_EQ(env.cpu.registers.sp, 0x0000);
        EXPECT_EQ(env.cpu.registers.f, 0x80);
    }

    // ADD SP,e8
    struct AddSpCase
    {
        Word sp;
        Byte offset;
        Word expected;
        Byte flags;
    };
    const AddSpCase add_sp_cases[] = {
        {0xFFFE, 0x01, 0xFFFF, 0x00},
        {0xFFF8, 0x08, 0x0000, 0x30},
        {0x0100, 0xFF, 0x00FF, 0x00},
        {0x000F, 0xFF, 0x000E, 0x30},
        {0xFFFE, 0xFE, 0xFFFC, 0x30},
    };
    for (const AddSpCase &test : add_sp_cases)
    {
        TestEnv env;
        env.cpu.registers.sp = test.sp;
        env.cpu.registers.f = 0xF0;
        env.Load({0xE8, test.offset});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, test.expected);
        EXPECT_EQ(env.cpu.registers.f, test.flags);
    }

    // LD HL,SP+e8
    for (const AddSpCase &test : add_sp_cases)
    {
        TestEnv env;
        env.cpu.registers.sp = test.sp;
        env.cpu.registers.f = 0xF0;
        env.Load({0xF8, test.offset});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetHL(env.cpu), test.expected);
        EXPECT_EQ(env.cpu.registers.sp, test.sp);
        EXPECT_EQ(env.cpu.registers.f, test.flags);
    }

    // LD SP,HL
    {
        TestEnv env;
        SetHL(env.cpu, 0x1234);
        env.Load({0xF9});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.sp, 0x1234);
    }
}

static void TestRotatesAndCb()
{
    // Unprefixed rotates
    {
        TestEnv env;
        env.cpu.registers.a = 0x85;
        env.cpu.registers.f = 0xF0;
        env.Load({0x07}); // RLCA
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x0B);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.cpu.registers.f = 0xF0;
        env.Load({0x07}); // RLCA with zero result -> Z still 0
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x01;
        env.cpu.registers.f = 0xF0;
        env.Load({0x0F}); // RRCA
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x80);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x80;
        env.cpu.registers.f = 0x10;
        env.Load({0x17}); // RLA with carry in 1
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x01);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.cpu.registers.f = 0xF0;
        env.Load({0x17}); // RLA zero with carry in 1
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x01);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x01;
        env.cpu.registers.f = 0x10;
        env.Load({0x1F}); // RRA with carry in 1
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x80);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.cpu.registers.f = 0xF0;
        env.Load({0x1F}); // RRA zero with carry in 1
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x80);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }

    // CB rotates/shifts
    auto runCbReg = [](Byte cb, Byte initial, Byte initial_f, Byte expected,
                       Byte expected_f, unsigned cycles = 8u) {
        TestEnv env;
        env.cpu.registers.b = initial;
        env.cpu.registers.f = initial_f;
        env.Load({0xCB, cb});
        EXPECT_EQ(env.Step(), cycles);
        EXPECT_EQ(env.cpu.registers.b, expected);
        EXPECT_EQ(env.cpu.registers.f, expected_f);
    };
    runCbReg(0x00, 0x80, 0x00, 0x01, 0x10); // RLC B
    runCbReg(0x00, 0x00, 0xF0, 0x00, 0x80); // RLC B zero sets Z
    runCbReg(0x08, 0x01, 0x00, 0x80, 0x10); // RRC B
    runCbReg(0x08, 0x00, 0xF0, 0x00, 0x80); // RRC B zero
    runCbReg(0x10, 0x80, 0x00, 0x00, 0x90); // RL B
    runCbReg(0x10, 0x00, 0x10, 0x01, 0x00); // RL B carry in
    runCbReg(0x18, 0x01, 0x00, 0x00, 0x90); // RR B
    runCbReg(0x18, 0x00, 0x10, 0x80, 0x00); // RR B carry in
    runCbReg(0x20, 0x80, 0x00, 0x00, 0x90); // SLA B
    runCbReg(0x20, 0x40, 0xF0, 0x80, 0x00); // SLA B
    runCbReg(0x28, 0x81, 0x00, 0xC0, 0x10); // SRA B
    runCbReg(0x28, 0x01, 0x00, 0x00, 0x90); // SRA B
    runCbReg(0x30, 0x3C, 0xF0, 0xC3, 0x00); // SWAP B
    runCbReg(0x30, 0x00, 0xF0, 0x00, 0x80); // SWAP B zero
    runCbReg(0x38, 0x81, 0x00, 0x40, 0x10); // SRL B
    runCbReg(0x38, 0x01, 0x00, 0x00, 0x90); // SRL B

    // RLC (HL)
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0xC0;
        env.cpu.registers.f = 0x00;
        env.Load({0xCB, 0x06});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.mem.data[0xC000], 0x81);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }

    // BIT b,r and BIT b,(HL)
    for (unsigned bit = 0; bit < 8; ++bit)
    {
        TestEnv env;
        env.cpu.registers.a = static_cast<Byte>(1u << bit);
        env.cpu.registers.f = 0x10;
        env.Load({0xCB, static_cast<Byte>(0x47u | (bit << 3))});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
    }
    {
        TestEnv env;
        env.cpu.registers.a = 0x80;
        env.cpu.registers.f = 0x10;
        env.Load({0xCB, 0x77}); // BIT 6,A
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.f, 0xB0);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x02;
        env.cpu.registers.f = 0x10;
        env.Load({0xCB, 0x4E}); // BIT 1,(HL)
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x00;
        env.cpu.registers.f = 0x10;
        env.Load({0xCB, 0x4E}); // BIT 1,(HL) zero
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.f, 0xB0);
    }

    // SET/RES across all bits
    for (unsigned bit = 0; bit < 8; ++bit)
    {
        TestEnv env;
        env.cpu.registers.b = 0x00;
        env.cpu.registers.f = 0xE0;
        env.Load({0xCB, static_cast<Byte>(0xC0u | (bit << 3))});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.b, static_cast<Byte>(1u << bit));
        EXPECT_EQ(env.cpu.registers.f, 0xE0);

        TestEnv reset_env;
        reset_env.cpu.registers.b = 0xFF;
        reset_env.cpu.registers.f = 0xE0;
        reset_env.Load({0xCB, static_cast<Byte>(0x80u | (bit << 3))});
        EXPECT_EQ(reset_env.Step(), 8u);
        EXPECT_EQ(reset_env.cpu.registers.b, static_cast<Byte>(~((1u << bit))) & 0xFF);
        EXPECT_EQ(reset_env.cpu.registers.f, 0xE0);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0xFF;
        env.cpu.registers.f = 0xE0;
        env.Load({0xCB, 0x86}); // RES 0,(HL)
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.mem.data[0xC000], 0xFE);
        EXPECT_EQ(env.cpu.registers.f, 0xE0);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x00;
        env.cpu.registers.f = 0xE0;
        env.Load({0xCB, 0xFE}); // SET 7,(HL)
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.mem.data[0xC000], 0x80);
        EXPECT_EQ(env.cpu.registers.f, 0xE0);
    }

    // All 256 CB opcodes have the correct timing
    for (unsigned cb = 0; cb < 256; ++cb)
    {
        TestEnv env;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0xC000] = 0x55;
        env.Load({0xCB, static_cast<Byte>(cb)});
        const unsigned reg = cb & 7u;
        const unsigned group = (cb >> 6) & 3u;
        unsigned expected_cycles = 8;
        if (reg == 6)
        {
            expected_cycles = (group == 1) ? 12u : 16u;
        }
        EXPECT_EQ(env.Step(), expected_cycles);
    }
}

static void TestDaa()
{
    // ADD 0x45 + 0x38 = 0x7D, DAA -> 0x83
    {
        TestEnv env;
        env.cpu.registers.a = 0x45;
        env.Load({0xC6, 0x38, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x7D);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x83);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    // ADD 0x99 + 0x01 = 0x9A, DAA -> 0x00 with Z and C
    {
        TestEnv env;
        env.cpu.registers.a = 0x99;
        env.Load({0xC6, 0x01, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x9A);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0x90);
    }
    // SUB 0x15 - 0x06 = 0x0F, DAA -> 0x09
    {
        TestEnv env;
        env.cpu.registers.a = 0x15;
        env.Load({0xD6, 0x06, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x0F);
        EXPECT_EQ(env.cpu.registers.f, 0x60);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x09);
        EXPECT_EQ(env.cpu.registers.f, 0x40);
    }
    // SUB 0x00 - 0x01 = 0xFF, DAA -> 0x99 with N and C
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.Load({0xD6, 0x01, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0xFF);
        EXPECT_EQ(env.cpu.registers.f, 0x70);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x99);
        EXPECT_EQ(env.cpu.registers.f, 0x50);
    }
    // ADD 0x79 + 0x35 = 0xAE, DAA -> 0x14 with C
    {
        TestEnv env;
        env.cpu.registers.a = 0x79;
        env.Load({0xC6, 0x35, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0xAE);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x14);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    // ADD 0x99 + 0x99 = 0x32, DAA -> 0x98 with C
    {
        TestEnv env;
        env.cpu.registers.a = 0x99;
        env.Load({0xC6, 0x99, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x32);
        EXPECT_EQ(env.cpu.registers.f, 0x30);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x98);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    // ADC 0x48 + 0x28 + carry = 0x71, DAA -> 0x77
    {
        TestEnv env;
        env.cpu.registers.a = 0x48;
        env.cpu.registers.f = 0x10;
        env.Load({0xCE, 0x28, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x71);
        EXPECT_EQ(env.cpu.registers.f, 0x20);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x77);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    // ADD 0x08 + 0x08 = 0x10, DAA -> 0x16
    {
        TestEnv env;
        env.cpu.registers.a = 0x08;
        env.Load({0xC6, 0x08, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x10);
        EXPECT_EQ(env.cpu.registers.f, 0x20);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x16);
        EXPECT_EQ(env.cpu.registers.f, 0x00);
    }
    // SBC 0x10 - 0x01 - carry = 0x0E, DAA -> 0x08
    {
        TestEnv env;
        env.cpu.registers.a = 0x10;
        env.cpu.registers.f = 0x10;
        env.Load({0xDE, 0x01, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.a, 0x0E);
        EXPECT_EQ(env.cpu.registers.f, 0x60);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x08);
        EXPECT_EQ(env.cpu.registers.f, 0x40);
    }
    // DAA zero result after ADD
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.Load({0xC6, 0x00, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0x80);
    }
    // DAA zero result after SUB
    {
        TestEnv env;
        env.cpu.registers.a = 0x50;
        env.Load({0xD6, 0x50, 0x27});
        EXPECT_EQ(env.Step(), 8u);
        EXPECT_EQ(env.cpu.registers.f, 0xC0);
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0x00);
        EXPECT_EQ(env.cpu.registers.f, 0xC0);
    }
}

static void TestMiscFlags()
{
    // CPL
    {
        TestEnv env;
        env.cpu.registers.a = 0x55;
        env.cpu.registers.f = 0x90;
        env.Load({0x2F});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.a, 0xAA);
        EXPECT_EQ(env.cpu.registers.f, 0xF0);
    }
    // SCF
    {
        TestEnv env;
        env.cpu.registers.f = 0xE0;
        env.Load({0x37});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.f, 0x90);
    }
    {
        TestEnv env;
        env.cpu.registers.f = 0x00;
        env.Load({0x37});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    // CCF
    {
        TestEnv env;
        env.cpu.registers.f = 0x00;
        env.Load({0x3F});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
    }
    {
        TestEnv env;
        env.cpu.registers.f = 0xF0;
        env.Load({0x3F});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.f, 0x80);
    }
    // F low nibble is always masked
    {
        TestEnv env;
        env.cpu.registers.f = 0xFF;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.f, 0xF0);
    }
}

static void TestJumps()
{
    // JP a16
    {
        TestEnv env;
        env.Load({0xC3, 0x34, 0x12});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, 0x1234);
    }
    // JP cc: NZ, Z, NC, C
    struct JpCase
    {
        Byte opcode;
        Byte taken_f;
        Byte not_taken_f;
    };
    const JpCase jp_cases[] = {
        {0xC2, 0x00, 0x80},
        {0xCA, 0x80, 0x00},
        {0xD2, 0x00, 0x10},
        {0xDA, 0x10, 0x00},
    };
    for (const JpCase &test : jp_cases)
    {
        TestEnv taken;
        taken.cpu.registers.f = test.taken_f;
        taken.Load({test.opcode, 0x34, 0x12});
        EXPECT_EQ(taken.Step(), 16u);
        EXPECT_EQ(taken.cpu.registers.pc, 0x1234);

        TestEnv not_taken;
        not_taken.cpu.registers.f = test.not_taken_f;
        not_taken.Load({test.opcode, 0x34, 0x12});
        EXPECT_EQ(not_taken.Step(), 12u);
        EXPECT_EQ(not_taken.cpu.registers.pc, 0x0103);
    }
    // JP HL
    {
        TestEnv env;
        SetHL(env.cpu, 0x4321);
        env.Load({0xE9});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x4321);
    }

    // JR e
    {
        TestEnv env;
        env.Load({0x18, 0xFE});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0100);
    }
    {
        TestEnv env;
        env.Load({0x18, 0x02});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0104);
    }
    // JR cc
    const JpCase jr_cases[] = {
        {0x20, 0x00, 0x80},
        {0x28, 0x80, 0x00},
        {0x30, 0x00, 0x10},
        {0x38, 0x10, 0x00},
    };
    for (const JpCase &test : jr_cases)
    {
        TestEnv taken;
        taken.cpu.registers.f = test.taken_f;
        taken.Load({test.opcode, 0x05});
        EXPECT_EQ(taken.Step(), 12u);
        EXPECT_EQ(taken.cpu.registers.pc, 0x0107);

        TestEnv not_taken;
        not_taken.cpu.registers.f = test.not_taken_f;
        not_taken.Load({test.opcode, 0x05});
        EXPECT_EQ(not_taken.Step(), 8u);
        EXPECT_EQ(not_taken.cpu.registers.pc, 0x0102);
    }
    // Negative JR offset
    {
        TestEnv env;
        env.cpu.registers.f = 0x10;
        env.Load({0x38, 0xFB}); // JR C, -5
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.pc, 0x00FD);
    }
}

static void TestCallsReturnsAndRst()
{
    // CALL a16
    {
        TestEnv env;
        env.Load({0xCD, 0x34, 0x12});
        EXPECT_EQ(env.Step(), 24u);
        EXPECT_EQ(env.cpu.registers.pc, 0x1234);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x03);
    }
    // CALL then RET
    {
        TestEnv env;
        env.Load({0xCD, 0x00, 0x02});
        env.mem.data[0x0200] = 0xC9;
        EXPECT_EQ(env.Step(), 24u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0200);
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0103);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    // CALL cc
    const struct
    {
        Byte opcode;
        Byte taken_f;
        Byte not_taken_f;
    } call_cases[] = {
        {0xC4, 0x00, 0x80},
        {0xCC, 0x80, 0x00},
        {0xD4, 0x00, 0x10},
        {0xDC, 0x10, 0x00},
    };
    for (const auto &test : call_cases)
    {
        TestEnv taken;
        taken.cpu.registers.f = test.taken_f;
        taken.Load({test.opcode, 0x34, 0x12});
        EXPECT_EQ(taken.Step(), 24u);
        EXPECT_EQ(taken.cpu.registers.pc, 0x1234);
        EXPECT_EQ(taken.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(taken.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(taken.mem.data[0xFFFC], 0x03);

        TestEnv not_taken;
        not_taken.cpu.registers.f = test.not_taken_f;
        not_taken.Load({test.opcode, 0x34, 0x12});
        EXPECT_EQ(not_taken.Step(), 12u);
        EXPECT_EQ(not_taken.cpu.registers.pc, 0x0103);
        EXPECT_EQ(not_taken.cpu.registers.sp, 0xFFFE);
    }

    // RET
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x34;
        env.mem.data[0xFFFD] = 0x12;
        env.Load({0xC9});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, 0x1234);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    // RET cc
    const struct
    {
        Byte opcode;
        Byte taken_f;
        Byte not_taken_f;
    } ret_cases[] = {
        {0xC0, 0x00, 0x80},
        {0xC8, 0x80, 0x00},
        {0xD0, 0x00, 0x10},
        {0xD8, 0x10, 0x00},
    };
    for (const auto &test : ret_cases)
    {
        TestEnv taken;
        taken.cpu.registers.f = test.taken_f;
        taken.cpu.registers.sp = 0xFFFC;
        taken.mem.data[0xFFFC] = 0x34;
        taken.mem.data[0xFFFD] = 0x12;
        taken.Load({test.opcode});
        EXPECT_EQ(taken.Step(), 20u);
        EXPECT_EQ(taken.cpu.registers.pc, 0x1234);
        EXPECT_EQ(taken.cpu.registers.sp, 0xFFFE);

        TestEnv not_taken;
        not_taken.cpu.registers.f = test.not_taken_f;
        not_taken.cpu.registers.sp = 0xFFFC;
        not_taken.mem.data[0xFFFC] = 0x34;
        not_taken.mem.data[0xFFFD] = 0x12;
        not_taken.Load({test.opcode});
        EXPECT_EQ(not_taken.Step(), 8u);
        EXPECT_EQ(not_taken.cpu.registers.pc, 0x0101);
        EXPECT_EQ(not_taken.cpu.registers.sp, 0xFFFC);
    }
    // RETI enables IME immediately
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x34;
        env.mem.data[0xFFFD] = 0x12;
        env.Load({0xD9});
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, 0x1234);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
        EXPECT_EQ(env.cpu.ime, true);
    }
    // RST vectors
    const Byte rst_opcodes[] = {0xC7, 0xCF, 0xD7, 0xDF, 0xE7, 0xEF, 0xF7, 0xFF};
    for (unsigned i = 0; i < 8; ++i)
    {
        TestEnv env;
        env.Load({rst_opcodes[i]});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, i * 8u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x01);
    }
}

static void TestPushPop()
{
    // PUSH BC/DE/HL
    {
        TestEnv env;
        SetBC(env.cpu, 0x1234);
        env.Load({0xC5});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x12);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x34);
    }
    {
        TestEnv env;
        SetDE(env.cpu, 0xABCD);
        env.Load({0xD5});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0xAB);
        EXPECT_EQ(env.mem.data[0xFFFC], 0xCD);
    }
    {
        TestEnv env;
        SetHL(env.cpu, 0x5678);
        env.Load({0xE5});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x56);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x78);
    }
    // PUSH AF, low nibble of F is zero
    {
        TestEnv env;
        env.cpu.registers.a = 0x12;
        env.cpu.registers.f = 0xBF;
        env.Load({0xF5});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x12);
        EXPECT_EQ(env.mem.data[0xFFFC], 0xB0);
    }
    // POP BC/DE/HL
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x34;
        env.mem.data[0xFFFD] = 0x12;
        env.Load({0xC1});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetBC(env.cpu), 0x1234);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0xCD;
        env.mem.data[0xFFFD] = 0xAB;
        env.Load({0xD1});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetDE(env.cpu), 0xABCD);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x78;
        env.mem.data[0xFFFD] = 0x56;
        env.Load({0xE1});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(GetHL(env.cpu), 0x5678);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    // POP AF masks low nibble
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x1F;
        env.mem.data[0xFFFD] = 0xAB;
        env.Load({0xF1});
        EXPECT_EQ(env.Step(), 12u);
        EXPECT_EQ(env.cpu.registers.a, 0xAB);
        EXPECT_EQ(env.cpu.registers.f, 0x10);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
    // Round trip of all pairs
    {
        TestEnv env;
        SetBC(env.cpu, 0x1111);
        SetDE(env.cpu, 0x2222);
        SetHL(env.cpu, 0x3333);
        env.cpu.registers.a = 0x44;
        env.cpu.registers.f = 0x80;
        env.Load({0xC5, 0xD5, 0xE5, 0xF5,
                  0xF1, 0xE1, 0xD1, 0xC1});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFF6);
        SetBC(env.cpu, 0);
        SetDE(env.cpu, 0);
        SetHL(env.cpu, 0);
        env.cpu.registers.a = 0;
        env.cpu.registers.f = 0;
        EXPECT_EQ(env.Step(), 12u); // POP AF
        EXPECT_EQ(env.cpu.registers.a, 0x44);
        EXPECT_EQ(env.cpu.registers.f, 0x80);
        EXPECT_EQ(env.Step(), 12u); // POP HL
        EXPECT_EQ(GetHL(env.cpu), 0x3333);
        EXPECT_EQ(env.Step(), 12u); // POP DE
        EXPECT_EQ(GetDE(env.cpu), 0x2222);
        EXPECT_EQ(env.Step(), 12u); // POP BC
        EXPECT_EQ(GetBC(env.cpu), 0x1111);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFE);
    }
}

static void TestInterruptsAndEi()
{
    // Basic dispatch: VBlank
    {
        TestEnv env;
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 20u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0040);
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x00);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x00);
    }
    // Each interrupt vector, priority and IF clearing
    for (unsigned i = 0; i < 5; ++i)
    {
        TestEnv env;
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = static_cast<Byte>(1u << i);
        env.mem.data[0xFF0F] = 0x1F;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 20u);
        EXPECT_EQ(env.cpu.registers.pc, 0x40u + 8u * i);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x00);
        EXPECT_EQ(env.mem.data[0xFF0F], static_cast<Byte>(0x1F & ~(1u << i)));
        EXPECT_EQ(env.cpu.ime, false);
    }
    // Priority: lowest bit wins
    {
        TestEnv env;
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = 0x1F;
        env.mem.data[0xFF0F] = 0x1C; // Timer(2), Serial(3), Joypad(4)
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 20u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0050);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x18);
    }
    // Pending ignored when IME is clear
    {
        TestEnv env;
        env.cpu.ime = false;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x01);
    }
    // Only lower 5 bits participate
    {
        TestEnv env;
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = 0xFF;
        env.mem.data[0xFF0F] = 0x20;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.cpu.ime, true);
    }
    {
        TestEnv env;
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = 0x00;
        env.mem.data[0xFF0F] = 0x1F;
        env.Load({0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
    }

    // EI delayed by one instruction
    {
        TestEnv env;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        env.Load({0xFB, 0x00, 0x00});
        EXPECT_EQ(env.Step(), 4u); // EI
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.Step(), 4u); // NOP executes despite pending interrupt
        EXPECT_EQ(env.cpu.registers.pc, 0x0102);
        EXPECT_EQ(env.cpu.ime, true);
        EXPECT_EQ(env.Step(), 20u); // interrupt dispatched now
        EXPECT_EQ(env.cpu.registers.pc, 0x0040);
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x00);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x02);
    }
    // DI cancels pending EI
    {
        TestEnv env;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        env.Load({0xFB, 0xF3, 0x00});
        EXPECT_EQ(env.Step(), 4u); // EI
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.Step(), 4u); // DI
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.Step(), 4u); // NOP, still no IME
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.cpu.registers.pc, 0x0103);
    }
    // DI immediate
    {
        TestEnv env;
        env.cpu.ime = true;
        env.Load({0xF3});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.ime, false);
    }
    // RETI enables IME, and a pending interrupt is serviced on the next Step
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFC;
        env.mem.data[0xFFFC] = 0x00;
        env.mem.data[0xFFFD] = 0x02;
        env.mem.data[0xFFFF] = 0x04;
        env.mem.data[0xFF0F] = 0x04;
        env.Load({0xD9});
        EXPECT_EQ(env.Step(), 16u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0200);
        EXPECT_EQ(env.cpu.ime, true);
        EXPECT_EQ(env.Step(), 20u);
        EXPECT_EQ(env.cpu.registers.pc, 0x0050);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x00);
    }

    // HALT wakes and services interrupt when IME is set
    {
        TestEnv env;
        env.Load({0x76, 0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.halted, true);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        env.cpu.ime = true;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        EXPECT_EQ(env.Step(), 4u); // wake
        EXPECT_EQ(env.cpu.halted, false);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x01);
        EXPECT_EQ(env.Step(), 20u); // service interrupt
        EXPECT_EQ(env.cpu.registers.pc, 0x0040);
        EXPECT_EQ(env.cpu.ime, false);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x00);
        EXPECT_EQ(env.cpu.registers.sp, 0xFFFC);
        EXPECT_EQ(env.mem.data[0xFFFD], 0x01);
        EXPECT_EQ(env.mem.data[0xFFFC], 0x01);
    }

    // HALT wakes and resumes execution when IME is clear
    {
        TestEnv env;
        env.Load({0x76, 0x3E, 0x55, 0x00});
        EXPECT_EQ(env.Step(), 4u);
        EXPECT_EQ(env.cpu.halted, true);
        EXPECT_EQ(env.Step(), 4u); // no pending, still halted
        EXPECT_EQ(env.cpu.halted, true);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        env.mem.data[0xFFFF] = 0x02;
        env.mem.data[0xFF0F] = 0x02;
        EXPECT_EQ(env.Step(), 4u); // wake only
        EXPECT_EQ(env.cpu.halted, false);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x02);
        EXPECT_EQ(env.Step(), 8u); // LD A,0x55
        EXPECT_EQ(env.cpu.registers.a, 0x55);
        EXPECT_EQ(env.cpu.registers.pc, 0x0103);
        EXPECT_EQ(env.mem.data[0xFF0F], 0x02);
    }

    // HALT bug: IME clear with pending interrupt fails to increment PC once
    {
        TestEnv env;
        env.cpu.registers.a = 0x00;
        env.mem.data[0xFFFF] = 0x01;
        env.mem.data[0xFF0F] = 0x01;
        env.Load({0x76, 0x3C, 0x3C, 0x3C});
        EXPECT_EQ(env.Step(), 4u); // HALT
        EXPECT_EQ(env.cpu.halted, false);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.Step(), 4u); // INC A, PC stays 0x0101
        EXPECT_EQ(env.cpu.registers.a, 0x01);
        EXPECT_EQ(env.cpu.registers.pc, 0x0101);
        EXPECT_EQ(env.Step(), 4u); // INC A, PC advances to 0x0102
        EXPECT_EQ(env.cpu.registers.a, 0x02);
        EXPECT_EQ(env.cpu.registers.pc, 0x0102);
        EXPECT_EQ(env.Step(), 4u); // INC A from 0x0102
        EXPECT_EQ(env.cpu.registers.a, 0x03);
        EXPECT_EQ(env.cpu.registers.pc, 0x0103);
    }
}

static void TestAllOpcodeTiming()
{
    static const unsigned table[256] = {
        // 0x00 - 0x0F
        4, 12, 8, 8, 4, 4, 8, 4, 20, 8, 8, 8, 4, 4, 8, 4,
        // 0x10 - 0x1F
        4, 12, 8, 8, 4, 4, 8, 4, 12, 8, 8, 8, 4, 4, 8, 4,
        // 0x20 - 0x2F (with F=0: JR NZ taken, JR Z not, JR NC taken, JR C not)
        12, 12, 8, 8, 4, 4, 8, 4, 8, 8, 8, 8, 4, 4, 8, 4,
        // 0x30 - 0x3F
        12, 12, 8, 8, 12, 12, 12, 4, 8, 8, 8, 8, 4, 4, 8, 4,
        // 0x40 - 0x4F
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0x50 - 0x5F
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0x60 - 0x6F
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0x70 - 0x7F
        8, 8, 8, 8, 8, 8, 4, 8, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0x80 - 0x8F
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0x90 - 0x9F
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0xA0 - 0xAF
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0xB0 - 0xBF
        4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 4, 4, 4, 8, 4,
        // 0xC0 - 0xCF (with F=0: RET NZ taken, RET Z not, JP NZ taken, CALL NZ taken)
        20, 12, 16, 16, 24, 16, 8, 16, 8, 16, 12, 8, 12, 24, 8, 16,
        // 0xD0 - 0xDF (NC taken, C not)
        20, 12, 16, 4, 24, 16, 8, 16, 8, 16, 12, 4, 12, 4, 8, 16,
        // 0xE0 - 0xEF
        12, 12, 8, 4, 4, 16, 8, 16, 16, 4, 16, 4, 4, 4, 8, 16,
        // 0xF0 - 0xFF
        12, 12, 8, 4, 4, 16, 8, 16, 12, 8, 16, 4, 4, 4, 8, 16,
    };

    for (unsigned opcode = 0; opcode < 256; ++opcode)
    {
        TestEnv env;
        env.cpu.registers.sp = 0xFFFE;
        env.cpu.registers.f = 0x00;
        SetHL(env.cpu, 0xC000);
        env.mem.data[0x0100] = static_cast<Byte>(opcode);
        env.mem.data[0x0101] = 0x00;
        env.mem.data[0x0102] = 0x00;
        env.mem.data[0x0103] = 0x00;
        env.cpu.registers.pc = 0x0100;
        const unsigned cycles = env.Step();
        EXPECT_EQ(cycles, table[opcode]);
    }
}

int main()
{
    TestReset();
    TestLoads();
    TestAlu();
    TestIncDec();
    Test16BitArithmetic();
    TestRotatesAndCb();
    TestDaa();
    TestMiscFlags();
    TestJumps();
    TestCallsReturnsAndRst();
    TestPushPop();
    TestInterruptsAndEi();
    TestAllOpcodeTiming();

    std::print("{} checks, {} failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
