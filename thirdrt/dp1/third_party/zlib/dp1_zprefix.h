/* dp1_zprefix.h -- Strict symbol isolation prefix for dp1's vendored zlib 1.4.
 *
 * Renames EVERY external zlib function and global data symbol to edk_dp1_z_*
 * so that dp1_static.lib / dp1_static.a can be statically linked alongside any
 * other support library or host application that embeds zlib (with or without
 * standard Z_PREFIX) with ZERO linker symbol collisions.
 */
#ifndef EDK_DP1_ZPREFIX_H
#define EDK_DP1_ZPREFIX_H

/* Internal shared data tables and routines */
#define _dist_code              edk_dp1_z__dist_code
#define _length_code            edk_dp1_z__length_code
#define _tr_align               edk_dp1_z__tr_align
#define _tr_flush_bits          edk_dp1_z__tr_flush_bits
#define _tr_flush_block         edk_dp1_z__tr_flush_block
#define _tr_init                edk_dp1_z__tr_init
#define _tr_stored_block        edk_dp1_z__tr_stored_block
#define _tr_tally               edk_dp1_z__tr_tally
#define deflate_copyright       edk_dp1_z_deflate_copyright
#define inflate_copyright       edk_dp1_z_inflate_copyright
#define inflate9_copyright      edk_dp1_z_inflate9_copyright
#define inflate_fast            edk_dp1_z_inflate_fast
#define inflate_table           edk_dp1_z_inflate_table
#define inflate_fixed           edk_dp1_z_inflate_fixed
#define z_errmsg                edk_dp1_z_errmsg
#define z_verbose               edk_dp1_z_verbose
#define z_error                 edk_dp1_z_error
#define zcalloc                 edk_dp1_z_zcalloc
#define zcfree                  edk_dp1_z_zcfree

/* Checksums */
#define adler32                 edk_dp1_z_adler32
#define adler32_combine         edk_dp1_z_adler32_combine
#define adler32_combine64       edk_dp1_z_adler32_combine64
#define adler32_z               edk_dp1_z_adler32_z
#define crc32                   edk_dp1_z_crc32
#define crc32_combine           edk_dp1_z_crc32_combine
#define crc32_combine64         edk_dp1_z_crc32_combine64
#define crc32_combine_gen       edk_dp1_z_crc32_combine_gen
#define crc32_combine_gen64     edk_dp1_z_crc32_combine_gen64
#define crc32_combine_op        edk_dp1_z_crc32_combine_op
#define crc32_z                 edk_dp1_z_crc32_z
#define get_crc_table           edk_dp1_z_get_crc_table

/* Compress / Uncompress */
#define compress                edk_dp1_z_compress
#define compress2               edk_dp1_z_compress2
#define compress_z              edk_dp1_z_compress_z
#define compress2_z             edk_dp1_z_compress2_z
#define compressBound           edk_dp1_z_compressBound
#define compressBound_z         edk_dp1_z_compressBound_z
#define uncompress              edk_dp1_z_uncompress
#define uncompress2             edk_dp1_z_uncompress2
#define uncompress_z            edk_dp1_z_uncompress_z
#define uncompress2_z           edk_dp1_z_uncompress2_z

/* Deflate */
#define deflate                 edk_dp1_z_deflate
#define deflateBound            edk_dp1_z_deflateBound
#define deflateBound_z          edk_dp1_z_deflateBound_z
#define deflateCopy             edk_dp1_z_deflateCopy
#define deflateEnd              edk_dp1_z_deflateEnd
#define deflateGetDictionary    edk_dp1_z_deflateGetDictionary
#define deflateInit2_           edk_dp1_z_deflateInit2_
#define deflateInit_            edk_dp1_z_deflateInit_
#define deflateParams           edk_dp1_z_deflateParams
#define deflatePending          edk_dp1_z_deflatePending
#define deflatePrime            edk_dp1_z_deflatePrime
#define deflateReset            edk_dp1_z_deflateReset
#define deflateResetKeep        edk_dp1_z_deflateResetKeep
#define deflateSetDictionary    edk_dp1_z_deflateSetDictionary
#define deflateSetHeader        edk_dp1_z_deflateSetHeader
#define deflateTune             edk_dp1_z_deflateTune
#define deflateUsed             edk_dp1_z_deflateUsed

/* Inflate */
#define inflate                 edk_dp1_z_inflate
#define inflateBack             edk_dp1_z_inflateBack
#define inflateBackEnd          edk_dp1_z_inflateBackEnd
#define inflateBackInit_        edk_dp1_z_inflateBackInit_
#define inflateCodesUsed        edk_dp1_z_inflateCodesUsed
#define inflateCopy             edk_dp1_z_inflateCopy
#define inflateEnd              edk_dp1_z_inflateEnd
#define inflateGetDictionary    edk_dp1_z_inflateGetDictionary
#define inflateGetHeader        edk_dp1_z_inflateGetHeader
#define inflateInit2_           edk_dp1_z_inflateInit2_
#define inflateInit_            edk_dp1_z_inflateInit_
#define inflateMark             edk_dp1_z_inflateMark
#define inflatePrime            edk_dp1_z_inflatePrime
#define inflateReset            edk_dp1_z_inflateReset
#define inflateReset2           edk_dp1_z_inflateReset2
#define inflateResetKeep        edk_dp1_z_inflateResetKeep
#define inflateSetDictionary    edk_dp1_z_inflateSetDictionary
#define inflateSync             edk_dp1_z_inflateSync
#define inflateSyncPoint        edk_dp1_z_inflateSyncPoint
#define inflateUndermine        edk_dp1_z_inflateUndermine
#define inflateValidate         edk_dp1_z_inflateValidate

/* Utility */
#define zError                  edk_dp1_z_zError
#define zlibCompileFlags        edk_dp1_z_zlibCompileFlags
#define zlibVersion             edk_dp1_z_zlibVersion

#endif /* EDK_DP1_ZPREFIX_H */
