#include "tld.h"
#include "test.h"
#include <stdio.h>

static int checks(void)
{
        tld_section("messages");
        #ifdef DEBUG
        tld_log("DEBUG");
        #endif
        tld_log("All good!");
        tld_warn("WARNING");
        if(1 == 0){
                TEST_FAIL("no longer");
        }

        int* f = NULL;
        double* d = NULL;

        tld_section("1D tld_galloc / tld_gfree");
        TEST_RUN(tld_galloc(&f, 1 << 24)); /* 64 MB: large, but sanitizer builds can run it */
        tld_debug("pointer: %p", (void *)f);
        for(int i = 0; i < 19;i++){
                f[i] = i;
        }
        TEST_RUN(tld_galloc(&d, 1900));
        tld_gfree(f);
        tld_gfree(d);
        tld_success("allocated and freed %d ints and 1900 doubles", 1 << 24);

        tld_section("2D tld_galloc / tld_gfree");
        float** mat = NULL;
        int dim1;
        int dim2;
        dim1 = 24;
        dim2 = 15;
        tld_kv("dims", "%d x %d", dim1, dim2);

        TEST_RUN(tld_galloc(&mat, dim1,dim2));

        for(int i = 0; i < dim1; i++){
                char row[256];
                int o = 0;
                for(int j = 0; j < dim2;j++){
                        mat[i][j] = TLD_MAX(i,j);
                        o += snprintf(row + o, sizeof row - (size_t)o, "%0.1f ", mat[i][j]);
                }
                tld_debug("%s", row);
        }

        tld_gfree(mat);
        tld_success("filled and freed the matrix");
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

/* unit-alloc ROWS [COLS]: tld_galloc a matrix, fill it, print it. */
static int demo(int n, char **args)
{
        int rows = atoi(args[0]);
        int cols = n > 1 ? atoi(args[1]) : rows;
        int **m = NULL;
        if(rows < 1 || cols < 1){
                TEST_FAIL("ROWS and COLS must be positive");
        }
        tld_section("tld_galloc(&m, %d, %d)", rows, cols);
        TEST_RUN(tld_galloc(&m, rows, cols));
        tld_debug("matrix at %p, row 0 at %p", (void *)m, (void *)m[0]);
        for(int i = 0; i < rows; i++){
                for(int j = 0; j < cols; j++){
                        m[i][j] = i * cols + j;
                        fprintf(stdout, "%d%c", m[i][j], j + 1 == cols ? '\n' : ' ');
                }
        }
        tld_gfree(m);
        tld_success("allocated, filled and freed %d x %d ints", rows, cols);
        return TLD_OK;
ERROR:
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[ROWS [COLS]]",
                  "With no arguments: logs a message and a warning, allocates and frees large\n"
                  "1D arrays and a 24 x 15 float matrix with tld_galloc/tld_gfree.\n"
                  "With ROWS [COLS]: allocates a ROWS x COLS int matrix (square if COLS is\n"
                  "omitted), fills it with row * COLS + col and prints it.\n"
                  "Example: unit-alloc 3 4");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
        } else {
                TEST_RUN(checks());
        }
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}
