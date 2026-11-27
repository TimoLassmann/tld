#include "tld.h"
#include "test.h"
#include <stdio.h>

int auc_test(void);

/* unit-auc LABEL:SCORE ...: AUC and best threshold of the user's predictions. */
static int demo(int n, char **args)
{
        double *labels = NULL;
        double *pred = NULL;
        double auc = 0.0;
        double thres = 0.0;
        int n_pos = 0;
        TEST_RUN(tld_galloc(&labels, n));
        TEST_RUN(tld_galloc(&pred, n));
        tld_section("AUC of %d predictions", n);
        for(int i = 0; i < n; i++){
                if(sscanf(args[i], "%lf:%lf", &labels[i], &pred[i]) != 2){
                        TEST_FAIL("expected LABEL:SCORE, got %s", args[i]);
                }
                n_pos += labels[i] > 0.0;
                tld_debug("label %g score %g", labels[i], pred[i]);
        }
        tld_kv("positives", "%d", n_pos);
        tld_kv("negatives", "%d", n - n_pos);
        TEST_RUN(tld_auc(labels, pred, n, NULL, &auc));
        TEST_RUN(tld_auc(labels, pred, n, &thres, NULL));
        fprintf(stdout, "AUC:       %f\n", auc);
        fprintf(stdout, "threshold: %f\n", thres);
        tld_success("done");
        tld_gfree(labels);
        tld_gfree(pred);
        return TLD_OK;
ERROR:
        tld_gfree(labels);
        tld_gfree(pred);
        return TLD_FAIL;
}

int main(int argc, char *argv[])
{
        test_init(&argc, argv, "[LABEL:SCORE ...]",
                  "With no arguments: computes the AUC and best threshold of fixed data sets with\n"
                  "tld_auc (both outputs, and each alone), and scans 10^6\n"
                  "thresholds.\n"
                  "With LABEL:SCORE: LABEL is 1 (positive) or 0 (negative), SCORE the prediction;\n"
                  "prints the AUC and the best threshold.\n"
                  "Example: unit-auc 1:0.9 1:0.4 0:0.5 0:0.1");
        if(argc > 1){
                TEST_RUN(demo(argc - 1, argv + 1));
                return EXIT_SUCCESS;
        }

        double labels[5] = { 1,1,0,0,0};
        double pred[5] = { 0.6125478,0.3642710,0.4321361,0.1402911,0.3848959};

        double auc = 0.0;
        double thres = 0.0;
        tld_section("five predictions");
        tld_auc(labels, pred, 5,&thres, &auc);
        tld_kv("AUC", "%f", auc);

        labels[3] = -0.000001;
        tld_kv("label", "-0.000001: tld_auc must reject it");
        test_expect_errors();
        tld_auc(labels, pred, 5,&thres, &auc);
        test_expect_errors_end();

        TEST_RUN(auc_test());
        tld_success("done");
        return EXIT_SUCCESS;
ERROR:
        return EXIT_FAILURE;
}

int auc_test(void)
{
        double pred[] = {
                0.612547843, 0.364270971, 0.432136142, 0.140291078, 0.384895941, 0.244415489,
                0.970641299, 0.890172812, 0.781781371, 0.868751832, 0.716680598, 0.360168796,
                0.547983407, 0.385240464, 0.423739359, 0.101699993, 0.628095575, 0.744769966,
                0.657732644, 0.490119891, 0.072369921, 0.172741714, 0.105722115, 0.890078186,
                0.945548941, 0.984667270, 0.360180429, 0.448687336, 0.014823599, 0.543533783,
                0.292368449, 0.701561487, 0.715459280, 0.714985914, 0.120604738, 0.319672178,
                0.911723615, 0.757325590, 0.090988280, 0.529402244, 0.257402979, 0.589909284,
                0.708412104, 0.326672910, 0.086546283, 0.879459891, 0.362693564, 0.230157183,
                0.779771989, 0.876086217, 0.353281048, 0.212014560, 0.703293499, 0.689075677,
                0.627012496, 0.240911145, 0.402801992, 0.134794140, 0.120473353, 0.665444679,
                0.536339509, 0.623494622, 0.885179651, 0.353777439, 0.408939895, 0.265686095,
                0.932159806, 0.248500489, 0.858876675, 0.491735594, 0.151350957, 0.694457482,
                0.496513160, 0.123504905, 0.499788081, 0.310718619, 0.907651100, 0.340078180,
                0.195097957, 0.371936985, 0.517308606, 0.419560072, 0.865639036, 0.018527600,
                0.539086009, 0.005422562, 0.772728821, 0.703885141, 0.348213542, 0.277656869,
                0.458674210, 0.059045866, 0.133257805, 0.083685883, 0.531958184, 0.429650397,
                0.717845453, 0.537091350, 0.212404891, 0.930846938, 0.083048377, 0.468610247,
                0.393378108, 0.663367560, 0.349540913, 0.194398425, 0.844415442, 0.959417835,
                0.211378771, 0.943432189, 0.598162949, 0.834803976, 0.576836208, 0.380396459,
                0.161874325, 0.912325837, 0.642933593, 0.392173971, 0.122284044, 0.586857799,
                0.180631658, 0.085993218, 0.700501359, 0.060413627, 0.531464015, 0.084254795,
                0.448484671, 0.938583020, 0.531006532, 0.785213140, 0.905121019, 0.748438143,
                0.605235403, 0.842974300, 0.835981859, 0.364288579, 0.492596896, 0.488179708,
                0.259278968, 0.991096434, 0.757364019, 0.288258273, 0.773336236, 0.040906997,
                0.110241034, 0.760726142, 0.984599159, 0.253271061, 0.697235328, 0.620501132,
                0.814586047, 0.300973098, 0.378092079, 0.016694412, 0.698826511, 0.658692553,
                0.470206008, 0.501489336, 0.239143340, 0.050999138, 0.088450984, 0.107031842,
                0.746588080, 0.480100183, 0.336592126, 0.579511087, 0.118555284, 0.233160827,
                0.461150807, 0.370549294, 0.770178504, 0.537336015, 0.463227453, 0.790240205,
                0.883431431, 0.745110673, 0.007746305, 0.012653524, 0.868331219, 0.439399995,
                0.540221346, 0.567043171, 0.035815400, 0.806543942, 0.248707470, 0.696702150,
                0.081439129, 0.336315317, 0.126480399, 0.636728451, 0.030235062, 0.268138293,
                0.983494405, 0.728536415, 0.739554341, 0.522384507, 0.858970526, 0.383807972,
                0.606960209, 0.138387070};

        double labels[] = {
                1, 1, 0, 0, 0, 1, 1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0, 1,
                1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0,
                0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 1,
                1, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 1, 0, 1, 1,
                1, 1, 1, 0, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 1, 1, 0, 1, 1, 0, 1, 0,
                0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0, 1, 0, 1, 0};

        int n = sizeof(labels) / sizeof(double);
        int m = sizeof(pred) / sizeof(double);
        tld_section("%d predictions", n);
        tld_debug("%d labels, %d predictions", n, m);
        double auc = 0.0;
        double thres = 0.0;
        tld_kv("scores", "%d distinct values", n);
        tld_auc(labels, pred, n,&thres, &auc);
        tld_kv("one call", "AUC %f threshold %f", auc, thres);
        tld_auc(labels, pred, n, NULL, &auc);
        tld_auc(labels, pred, n, &thres, NULL);
        tld_kv("two calls", "AUC %f threshold %f (each asked for on its own)", auc, thres);
        for(int i = 0; i  < n; i++){
                int c=  i%3;
                switch (c) {
                case 0:
                        pred[i] = 0.5;
                        break;
                case 1:
                        pred[i] = 0.730001;
                        break;
                case 2:
                        pred[i] = 0.9;
                }
        }
        tld_kv("scores", "three tied values: 0.5, 0.730001, 0.9");
        tld_auc(labels, pred, n,&thres, &auc);
        tld_kv("one call", "AUC %f threshold %f", auc, thres);
        tld_auc(labels, pred, n, NULL, &auc);
        tld_auc(labels, pred, n, &thres, NULL);
        tld_kv("two calls", "AUC %f threshold %f (each asked for on its own)", auc, thres);

        int n_error = 0;
        int n_error_test  = 0;
        struct tld_rng* rng = NULL;

        TEST_RUN(tld_rng_alloc(&rng, 0));
        for(int i = 0; i < n;i++){
                int p = (pred[i] > thres) ? 1 : 0;
                if( p != labels[i]){
                        n_error++;
                }
        }

        tld_section("scanning 1000000 thresholds");
        for(int c = 0; c < 1000000;c++){
                tld_progress(c + 1, 1000000, "thresholds");
                double t = (double)  c / (double) 1000000.0;
                n_error_test  = 0;
                for(int i = 0; i < n;i++){
                        int p = (pred[i] > t) ? 1 : 0;
                        if( p != labels[i]){
                                n_error_test++;
                        }
                }
                if(n_error_test < n_error){
                }
        }
        tld_rng_free(rng);

        return TLD_OK;
ERROR:
        if(rng){
                tld_rng_free(rng);
        }
        return TLD_FAIL;
}
