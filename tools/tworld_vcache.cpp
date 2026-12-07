// tworld_vcache.exe <in.tworld> <out.tworld> [--vcache]
// Marks closed meshes: each detail level's opaque parts are tested together (vertices welded by exact position; closed
// when every welded edge is used once in each direction, so the winding is consistent; the enclosed volume's sign
// says whether counter-clockwise faces point outward). The result goes into the submesh's spare field as 0x434C0001
// (outward) or 0x434C0002 (inward); the renderer culls those back faces (r_tworldCullClosed) without testing at load.
// --vcache also does the following (it measured no gain on Naboo's final data, so it is optional):
// Reorders the triangles of every opaque submesh range of a cooked world file (maps/<name>.tworld) for the GPU's
// vertex cache (Tom Forsyth's linear-speed method), once, offline, so the map loads with no extra work. Only the order
// of whole triangles inside each range changes: every triangle keeps its three vertices and its winding, vertices and
// all per-vertex data (light, UVs) are untouched, blended ranges keep their order (it is their draw order).
// Prints the vertex cache misses per triangle (32-entry FIFO estimate) before and after.
//   build: cl /nologo /O2 /EHsc /std:c++17 tworld_vcache.cpp
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <thread>
#include <atomic>
#include <algorithm>

#pragma pack(push, 1)
struct Header { char magic[4]; uint32_t version, numMaterials, numMeshes, numSubmeshes, numInstances, numVerts, numIndexes; float rest[16]; uint32_t reserved[4]; };
struct Material { char shader[64]; float tint[3]; uint32_t flags; };
struct Mesh { uint32_t firstVert, numVerts, firstIndex, numIndexes, numLods, lodFirstSub[3], lodNumSubs[3]; float center[3], radius; };
struct Submesh { uint32_t material, firstIndex, numIndexes, reserved; };
#pragma pack(pop)
static_assert( sizeof( Header ) == 112 && sizeof( Material ) == 80 && sizeof( Mesh ) == 60 && sizeof( Submesh ) == 16, "layout" );

static double MissRatio( const uint32_t *idx, size_t count ) {
	uint32_t fifo[32]; int n = 0, head = 0; size_t miss = 0;
	for ( size_t i = 0; i < count; i++ ) {
		bool hit = false;
		for ( int k = 0; k < n; k++ ) if ( fifo[k] == idx[i] ) { hit = true; break; }
		if ( !hit ) { miss++; if ( n < 32 ) fifo[n++] = idx[i]; else { fifo[head] = idx[i]; head = ( head + 1 ) & 31; } }
	}
	return (double)miss;
}

// one range, vertex ids made local first so the tables are as small as the range
static void Optimize( uint32_t *idx, size_t count ) {
	const size_t numTris = count / 3;
	if ( numTris < 2 ) return;
	std::vector<uint32_t> uniq( idx, idx + count );
	std::sort( uniq.begin(), uniq.end() );
	uniq.erase( std::unique( uniq.begin(), uniq.end() ), uniq.end() );
	const uint32_t nv = (uint32_t)uniq.size();
	std::vector<uint32_t> loc( count );
	for ( size_t i = 0; i < count; i++ ) loc[i] = (uint32_t)( std::lower_bound( uniq.begin(), uniq.end(), idx[i] ) - uniq.begin() );
	const int CACHE = 32;
	std::vector<uint32_t> remaining( nv, 0 ), offset( nv + 1, 0 ), triList( count );
	for ( size_t i = 0; i < count; i++ ) remaining[loc[i]]++;
	for ( uint32_t v = 0; v < nv; v++ ) offset[v + 1] = offset[v] + remaining[v];
	{ std::vector<uint32_t> fill( offset.begin(), offset.end() - 1 ); for ( size_t i = 0; i < count; i++ ) triList[fill[loc[i]]++] = (uint32_t)( i / 3 ); }
	std::vector<int> cachePos( nv, -1 );
	std::vector<float> vScore( nv );
	std::vector<char> emitted( numTris, 0 );
	auto score = [&]( uint32_t v ) -> float {
		if ( !remaining[v] ) return -1.0f;
		float sc = 0.0f; const int p = cachePos[v];
		if ( p >= 0 ) sc = ( p < 3 ) ? 0.75f : powf( 1.0f - (float)( p - 3 ) / (float)( CACHE - 3 ), 1.5f );
		return sc + 2.0f / sqrtf( (float)remaining[v] );
	};
	for ( uint32_t v = 0; v < nv; v++ ) vScore[v] = score( v );
	std::vector<uint32_t> out; out.reserve( count );
	std::vector<uint32_t> cache, next; cache.reserve( CACHE + 3 ); next.reserve( CACHE + 3 );
	size_t scan = 0; long best = -1;
	for ( size_t e = 0; e < numTris; e++ ) {
		if ( best < 0 ) { while ( scan < numTris && emitted[scan] ) scan++; if ( scan >= numTris ) break; best = (long)scan; }
		const size_t t = (size_t)best;
		emitted[t] = 1;
		next.clear();
		for ( int k = 0; k < 3; k++ ) {
			const uint32_t v = loc[t * 3 + k];
			out.push_back( idx[t * 3 + k] );
			next.push_back( v );
			remaining[v]--;
			for ( uint32_t a = offset[v]; a < offset[v] + remaining[v] + 1; a++ )
				if ( triList[a] == t ) { triList[a] = triList[offset[v] + remaining[v]]; break; }
		}
		for ( uint32_t v : cache ) if ( v != next[0] && v != next[1] && v != next[2] ) next.push_back( v );
		for ( size_t k = CACHE; k < next.size(); k++ ) cachePos[next[k]] = -1;
		if ( next.size() > (size_t)CACHE ) next.resize( CACHE );
		cache.swap( next );
		for ( size_t k = 0; k < cache.size(); k++ ) cachePos[cache[k]] = (int)k;
		best = -1; float bs = -1.0f;
		for ( uint32_t v : cache ) vScore[v] = score( v );
		for ( uint32_t v : cache )
			for ( uint32_t a = offset[v]; a < offset[v] + remaining[v]; a++ ) {
				const uint32_t tt = triList[a];
				const float sc = vScore[loc[tt * 3]] + vScore[loc[tt * 3 + 1]] + vScore[loc[tt * 3 + 2]];
				if ( sc > bs ) { bs = sc; best = (long)tt; }
			}
	}
	if ( out.size() == numTris * 3 ) memcpy( idx, out.data(), out.size() * 4 );
}

static int ClosedSign( const unsigned char *vert, uint32_t numVerts, const std::vector<uint32_t> &idx ) {
	auto P = [&]( uint32_t v ) { return (const float *)( vert + (size_t)v * 32 ); };
	if ( idx.size() < 12 || idx.size() % 3 ) return 0;
	std::vector<uint32_t> order( numVerts ), weld( numVerts );
	for ( uint32_t v = 0; v < numVerts; v++ ) order[v] = v;
	std::sort( order.begin(), order.end(), [&]( uint32_t a, uint32_t b ) { return memcmp( P( a ), P( b ), 12 ) < 0; } );
	uint32_t id = 0;
	for ( uint32_t k = 0; k < numVerts; k++ ) { if ( k && memcmp( P( order[k] ), P( order[k - 1] ), 12 ) ) id++; weld[order[k]] = id; }
	std::vector<uint64_t> edges; edges.reserve( idx.size() );
	double vol = 0.0;
	for ( size_t t = 0; t < idx.size(); t += 3 ) {
		if ( idx[t] >= numVerts || idx[t + 1] >= numVerts || idx[t + 2] >= numVerts ) return 0;
		const uint32_t a = weld[idx[t]], b = weld[idx[t + 1]], c = weld[idx[t + 2]];
		if ( a == b || b == c || a == c ) return 0;
		edges.push_back( (uint64_t)a << 32 | b ); edges.push_back( (uint64_t)b << 32 | c ); edges.push_back( (uint64_t)c << 32 | a );
		const float *p0 = P( idx[t] ), *p1 = P( idx[t + 1] ), *p2 = P( idx[t + 2] );
		vol += (double)p0[0] * ( (double)p1[1] * p2[2] - (double)p1[2] * p2[1] ) - (double)p0[1] * ( (double)p1[0] * p2[2] - (double)p1[2] * p2[0] )
			 + (double)p0[2] * ( (double)p1[0] * p2[1] - (double)p1[1] * p2[0] );
	}
	std::sort( edges.begin(), edges.end() );
	for ( size_t e = 0; e < edges.size(); e++ ) {
		if ( e && edges[e] == edges[e - 1] ) return 0;
		if ( !std::binary_search( edges.begin(), edges.end(), ( edges[e] << 32 ) | ( edges[e] >> 32 ) ) ) return 0;
	}
	return vol > 1e-3 ? 1 : vol < -1e-3 ? -1 : 0;
}

int main( int argc, char **argv ) {
	if ( argc < 3 ) { printf( "usage: tworld_vcache <in.tworld> <out.tworld>\n" ); return 1; }
	FILE *f = fopen( argv[1], "rb" ); if ( !f ) { printf( "cannot open %s\n", argv[1] ); return 1; }
	fseek( f, 0, SEEK_END ); const long long len = _ftelli64( f ); fseek( f, 0, SEEK_SET );
	std::vector<unsigned char> buf( (size_t)len );
	if ( fread( buf.data(), 1, buf.size(), f ) != buf.size() ) { printf( "read error\n" ); return 1; }
	fclose( f );
	Header *h = (Header *)buf.data();
	if ( memcmp( h->magic, "TWLD", 4 ) || h->version != 2 ) { printf( "not a version 2 cooked world\n" ); return 1; }
	Material *mat = (Material *)( h + 1 );
	Mesh *mesh = (Mesh *)( mat + h->numMaterials );
	Submesh *sub = (Submesh *)( mesh + h->numMeshes );
	unsigned char *inst = (unsigned char *)( sub + h->numSubmeshes );
	unsigned char *vert = inst + (size_t)h->numInstances * 68;
	uint32_t *index = (uint32_t *)( vert + (size_t)h->numVerts * 32 );
	if ( (unsigned char *)( index + h->numIndexes ) > buf.data() + buf.size() ) { printf( "file too short\n" ); return 1; }
	struct Range { uint32_t *p; size_t n; };
	std::vector<Range> ranges;
	for ( uint32_t i = 0; i < h->numMeshes; i++ ) {
		const Mesh &m = mesh[i];
		for ( uint32_t l = 0; l < m.numLods && l < 3; l++ )
			for ( uint32_t j = 0; j < m.lodNumSubs[l]; j++ ) {
				const Submesh &s = sub[m.lodFirstSub[l] + j];
				if ( s.material < h->numMaterials && ( mat[s.material].flags & 1 ) ) continue;		// blended
				if ( (uint64_t)m.firstIndex + s.firstIndex + s.numIndexes > h->numIndexes ) continue;
				ranges.push_back( { index + m.firstIndex + s.firstIndex, s.numIndexes } );
			}
	}
	const bool vcache = argc > 3 && !strcmp( argv[3], "--vcache" );
	// closed meshes, per detail level (the test does not depend on the triangle order)
	std::atomic<uint32_t> nextM{ 0 };
	std::atomic<size_t> closedSubs{ 0 }, closedTris{ 0 };
	const unsigned nt = std::max( 1u, std::thread::hardware_concurrency() );
	{
		std::vector<std::thread> th;
		for ( unsigned t = 0; t < nt; t++ ) th.emplace_back( [&] {
			for ( ;; ) {
				const uint32_t i = nextM.fetch_add( 1 ); if ( i >= h->numMeshes ) return;
				const Mesh &m = mesh[i];
				for ( uint32_t l = 0; l < m.numLods && l < 3; l++ ) {
					std::vector<uint32_t> opaque;
					for ( uint32_t j = 0; j < m.lodNumSubs[l]; j++ ) {
						const Submesh &s = sub[m.lodFirstSub[l] + j];
						if ( s.material < h->numMaterials && ( mat[s.material].flags & 0xFF01 ) ) continue;		// blended or see-through
						if ( (uint64_t)m.firstIndex + s.firstIndex + s.numIndexes > h->numIndexes ) continue;
						opaque.insert( opaque.end(), index + m.firstIndex + s.firstIndex, index + m.firstIndex + s.firstIndex + s.numIndexes );
					}
					const int sign = ( (uint64_t)m.firstVert + m.numVerts <= h->numVerts ) ? ClosedSign( vert + (size_t)m.firstVert * 32, m.numVerts, opaque ) : 0;
					for ( uint32_t j = 0; j < m.lodNumSubs[l]; j++ ) {
						Submesh &s = sub[m.lodFirstSub[l] + j];
						const bool op = !( s.material < h->numMaterials && ( mat[s.material].flags & 0xFF01 ) );
						s.reserved = ( sign && op ) ? ( 0x434C0000u | ( sign > 0 ? 1u : 2u ) ) : 0u;
						if ( sign && op ) { closedSubs++; closedTris += s.numIndexes / 3; }
					}
				}
			}
		} );
		for ( auto &t : th ) t.join();
	}
	double before = 0, after = 0, tris = 0;
	if ( vcache ) {
		for ( const Range &r : ranges ) { before += MissRatio( r.p, r.n ); tris += r.n / 3; }
		std::atomic<size_t> nextR{ 0 };
		std::vector<std::thread> th;
		for ( unsigned t = 0; t < nt; t++ ) th.emplace_back( [&] { for ( ;; ) { const size_t k = nextR.fetch_add( 1 ); if ( k >= ranges.size() ) return; Optimize( ranges[k].p, ranges[k].n ); } } );
		for ( auto &t : th ) t.join();
		for ( const Range &r : ranges ) after += MissRatio( r.p, r.n );
	}
	FILE *o = fopen( argv[2], "wb" ); if ( !o ) { printf( "cannot write %s\n", argv[2] ); return 1; }
	fwrite( buf.data(), 1, buf.size(), o ); fclose( o );
	printf( "{\"closed_submeshes\": %zu, \"closed_triangles\": %zu, \"vcache\": %s, \"misses_per_triangle_before\": %.3f, \"after\": %.3f}\n",
		(size_t)closedSubs, (size_t)closedTris, vcache ? "true" : "false", tris > 0 ? before / tris : 0.0, tris > 0 ? after / tris : 0.0 );
	return 0;
}
