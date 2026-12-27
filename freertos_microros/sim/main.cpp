#include "Vsimtop.h"
#include "verilated.h"
int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    Vsimtop t;
    t.clk = 0; t.rst_n = 1; t.eval();
    t.rst_n = 0; t.eval();
    for (int i = 0; i < 20; i++) { t.clk = !t.clk; t.eval(); }
    t.rst_n = 1;
    while (!Verilated::gotFinish()) { t.clk = !t.clk; t.eval(); }
    t.final();
}
