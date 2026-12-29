# Keep only the tested subset still present in the build host's trust store.
# Hash the Base64 payload, independent of line wrapping and PEM comments.
set(allowed
  74c37c3adf8b05ab39346a3179ec7b5d0215dc6ed217299ab2be0b1268e1fc40
  13959f357926821dfc2e7c011966db8250fa8fd95c22323488de3b37107352a6
  2a239ceb7856bb06da0d5ed1d398529e3e9ea738e136f2e49edf6d58729addc0
  e3d07255c8b54cd424d1ca659eb6858c43133cf0cc706058e4a30268b433631e
  48649e1dd6a90b8149f379da5edea2664f6b913e890daf236e6bc1e66c02b827
  37cda989ba71cbc8f018320a640713e8602657d8e1c1c50238802146e1e9f067
  a0ef161a51e29bac824c37d7a03e9166b8f9f38841d4cd466d63f24d16b09cdc
  9fdf168c20efcc318f0b735314cea53f99bf5108dab974be606ffba9ce70b390
  f8975c3d08de4b4e98ce44ee2513fb5ddda63330b5f970c03b44df4fd404d7fc
  510329ef4649b70bccda6ed60c98aa26a23120b2e25b5d05370da44f5222be73
  b43d9c3b80202bab75c6603634ab8ffc76e7b9129724c830fe19ac49181c81b1
  9bd02b0f448429ab1f1daf20bc9a9797954ca31782fc47b8f4d915137d4984a3
  a8e2b6917a4af3f5020813060e1d7b76d72a1d7e15ab55cdc47eb2978a9c4f23
  f4537865ce0125ee212eed13990e4c75abe9eaeaa205c8dc1c4b4fc1b2e44719
  a9d7756f37a6fbfcfc40e57949c18a329805bb6192d525ecc4b4b907af812172
  c396db5be93a620354e413b3baa825780e5c34c1cc2cbe9e3677ba5c20d1e23e
  881b073a886776a660d0f4cfa8999af94fb28e6297b2d1a8f7e2553a18135e9f
  d07a337aba6aa2e25d09d81181f5e78e9619baa9f568b500c3d979a77113152c
  ff43e1dfab4fc906798b4ec1fc45efa81bfb4480b8948bb873b9f237c52c1c06
  0cb147fdc077e8b049ec726c3857734580ba595b1fd283295be09b6e1c7abd64
  8a22b92d9b69828c414ae104bfe6c50d59d1154185e5784a64f7c7850aed8d00
  de5ae8464637a48636a78eec454235e598595945b045a7ee8f592172e4ab7fd1
  cf1dc8c5e92c6229b4073ed27905aaa2759c569e341ad75bb192dba384cd19d4
  5a8d6dea55739489482181a6a4f8c176c63632f413e18aa22d6945c0c3c7b7ab
  0688a99defdb0b2169ff851996662a7c96cd5d54a55e71a56381687de6b1d9e9
  714894784ea7c759aa84434a0c3623eeb82551655ca4085c8e275715836c5918
)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/assets/ca-bundle.crt" lines)
set(bundle "")
set(count 0)
foreach(line IN LISTS lines)
  if(line STREQUAL "-----BEGIN CERTIFICATE-----")
    set(payload "")
    set(block "${line}\n")
  elseif(line STREQUAL "-----END CERTIFICATE-----")
    string(SHA256 digest "${payload}")
    if(digest IN_LIST allowed)
      string(APPEND bundle "${block}${line}\n")
      math(EXPR count "${count}+1")
    endif()
    unset(block)
  elseif(DEFINED block)
    string(APPEND block "${line}\n")
    string(APPEND payload "${line}")
  endif()
endforeach()
if(count LESS 1 OR count GREATER 26)
  message(FATAL_ERROR "Unexpected TLS Lite root count")
endif()
message(STATUS "TLS Lite roots: ${count}")
file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/assets/lite.crt" "${bundle}")
