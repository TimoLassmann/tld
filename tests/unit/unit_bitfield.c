#include "tld.h"
#include "test.h"
#include <stdio.h>

/*
  Core functions to test tl_bitfiles implem

 */

int tl_bitfield_test1(void)
{
        tld_bitfield *b = NULL;
        int status = 0;
        tld_bitfield_alloc(&b, 100);
        for(int i = 0; i < 100; i++){
                tld_bitfield_set(b, i);
        }

        status = tld_bitfield_set(b, 100);
        if(status != TLD_FAIL){
                TEST_FAIL("tld_bitfield_set failed");
        }
        tld_bitfield_free(b);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/*
  A more difficult test would be to test the bitfield with a large number of bits
*/

int tl_bitfield_test2(void)
{
        tld_bitfield *b = NULL;
        int status = 0;
        tld_bitfield_alloc(&b, 1000000);
        for(int i = 0; i < 1000000; i++){
                tld_bitfield_set(b, i);
        }

        status = tld_bitfield_set(b, 1000000);
        if(status != TLD_FAIL){
                TEST_FAIL("tld_bitfield_set failed");
        }
        tld_bitfield_free(b);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/*
To make sure bits are set and can be retrieved
 */
int tl_bitfield_test3(void) {
        tld_bitfield *b = NULL;
        int status = 0;
        uint8_t bit = 0;
        tld_bitfield_alloc(&b, 100);
        for(int i = 0; i < 100; i++){
                tld_bitfield_set(b, i);
        }

        for(int i = 0; i < 100; i++){
                TEST_RUN(tld_bitfield_get(b, i,&bit));
                if(bit != 1){
                        TEST_FAIL("tld_bitfield_get failed");
                }
        }

        status = tld_bitfield_get(b, 100,&bit);
        if(status != TLD_FAIL){
                TEST_FAIL("tld_bitfield_get failed");
        }
        tld_bitfield_free(b);
        return TLD_OK;
ERROR:
        return TLD_FAIL;

}

/*
  Here I test the hamming distance function for bitfields
 */

int tl_bitfield_test4(void)
{
        tld_bitfield *b1 = NULL;
        tld_bitfield *b2 = NULL;
        int32_t dist = 0;

        tld_bitfield_alloc(&b1, 100);
        tld_bitfield_alloc(&b2, 100);
        for(int i = 0; i < 100; i++){
                tld_bitfield_set(b1, i);
        }

        for(int i = 0; i < 100; i++){
                tld_bitfield_set(b2, i);
        }

        TEST_RUN(tld_bitfield_hamming(b1, b2, NULL,&dist));
        if(dist != 0){
                TEST_FAIL("tld_bitfield_hamming failed (d = %d) A", dist);
        }

        tld_bitfield_clear(b2, 0);
        TEST_RUN(tld_bitfield_hamming(b1, b2, NULL,&dist));
        if(dist != 1){
                TEST_FAIL("tld_bitfield_hamming failed (d = %d) B", dist);
        }
        tld_bitfield_free(b1);
        tld_bitfield_free(b2);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* Test to set and get bits */
int tl_bitfield_test5(void)
{
        tld_bitfield *b = NULL;
        int status = 0;
        uint8_t bit = 0;
        tld_bitfield_alloc(&b, 100);
        for(int i = 0; i < 100; i++){
                tld_bitfield_set(b, i);
        }

        for(int i = 0; i < 100; i++){
                TEST_RUN(tld_bitfield_get(b, i,&bit));
                if(bit != 1){
                        TEST_FAIL("tld_bitfield_get failed");
                }
        }

        status = tld_bitfield_get(b, 100, &bit);
        if(status != TLD_FAIL){
                TEST_FAIL("tld_bitfield_get failed");
        }
        tld_bitfield_free(b);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* unit-bitfield SIZE BIT ...: set bits in a bitfield and print it. */
static int demo(int n, char **args)
{
        tld_bitfield *b = NULL;
        int size = atoi(args[0]);
        int n_set = 0;
        uint8_t bit = 0;
        if(size < 1){
                TEST_FAIL("SIZE must be positive");
        }
        tld_section("bitfield of %d bits", size);
        TEST_RUN(tld_bitfield_alloc(&b, size));
        for(int i = 1; i < n; i++){
                int idx = atoi(args[i]);
                if(tld_bitfield_set(b, idx) != TLD_OK){
                        TEST_FAIL("bit %d is outside 0..%d", idx, size - 1);
                }
                tld_debug("set bit %d", idx);
        }
        for(int i = 0; i < size; i++){
                TEST_RUN(tld_bitfield_get(b, i, &bit));
                n_set += bit;
                fputc(bit ? '1' : '0', stdout);
        }
        fputc('\n', stdout);
        fprintf(stdout, "%d of %d bits set\n", n_set, size);
        tld_success("done");
        tld_bitfield_free(b);
        return TLD_OK;
ERROR:
        if(b){
                tld_bitfield_free(b);
        }
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[SIZE [BIT ...]]",
                  "With no arguments: sets, gets, clears bits and computes Hamming distances,\n"
                  "including out-of-range indices that must fail (those print an ERROR line).\n"
                  "With SIZE [BIT ...]: allocates a SIZE-bit field, sets the given bits and\n"
                  "prints the field as 0/1 and the number of bits set.\n"
                  "Example: unit-bitfield 16 0 3 15");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }
        tld_log("Running tests for bitfield");
        tld_section("set 100 bits, set out of range");
        TEST_RUN(tl_bitfield_test1());
        tld_success("passed");
        tld_section("set 1000000 bits, set out of range");
        TEST_RUN(tl_bitfield_test2());
        tld_success("passed");

        tld_section("set and get 100 bits, get out of range");
        TEST_RUN(tl_bitfield_test3());
        tld_success("passed");
        tld_section("Hamming distance");
        TEST_RUN(tl_bitfield_test4());
        tld_success("passed");
        tld_section("set and get again");
        TEST_RUN(tl_bitfield_test5());
        tld_success("passed");
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
