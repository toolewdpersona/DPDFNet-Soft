// Build from an x64 MSVC developer prompt with /O2 /arch:AVX2 /std:c11.
// Including the implementation lets this test force both private dispatch paths.
#include "../third_party/dpdf-int8/native/runtime/int8.c"
#include <stdio.h>

static int compare_kernels(int k) {
    enum { rows=4, columns=64 };
    int8_t input[rows*512], packed[512*columns];
    int32_t reference[rows][columns], weight_sum[columns]={0}, result[columns];
    for (int i=0;i<rows*k;++i) input[i]=(int8_t)((i*17+i/13)%255-127);
    for (int row=0;row<rows;++row) for (int c=0;c<columns;++c) {
        int32_t total=0;
        for (int j=0;j<k;++j) {
            const int8_t w=(int8_t)((j*87+c*21+j/3)%255-127);
            if (!row) {
                packed[(c/8)*k*8+(j/4)*32+(c%8)*4+j%4]=w;
                weight_sum[c]+=w;
            }
            total+=w*input[row*k+j];
        }
        reference[row][c]=total;
    }
    const int vnni=supports_vnni();
    qdot64(input,packed,k,result);
    if (memcmp(result,reference[0],sizeof(result))) return 0;
    if (vnni) {
        dot_row_vnni(input,packed,k,weight_sum,result);
        if (memcmp(result,reference[0],sizeof(result))) return 0;
    }
    dpdf_qmatrix matrix={0};
    matrix.k=k; matrix.n=columns; matrix.packed=packed; matrix.sum=weight_sum;
    for (int use_vnni=0;use_vnni<=vnni;++use_vnni) {
        __m256i sums[8];
        matrix.vnni=use_vnni;
        dot_pair(&matrix,0,&matrix,56,input,sums);
        for (int row=0;row<rows;++row) {
            if (memcmp(&sums[row],reference[row],8*sizeof(int32_t)) ||
                memcmp(&sums[row+4],reference[row]+56,8*sizeof(int32_t))) return 0;
        }
    }
    return 1;
}

int main(void) {
    const int sizes[]={8,64,256,512};
    for (int i=0;i<4;++i) if (!compare_kernels(sizes[i])) {
        fprintf(stderr,"Kernel mismatch, k=%d\n",sizes[i]);
        return 1;
    }
    printf("Exact integer results: AVX2%s\n",supports_vnni()?" and AVX-512 VNNI":"");
    return 0;
}
